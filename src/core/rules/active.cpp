#include "core/rules/active.h"

#include "core/active/active_report.h"
#include "core/active/disk_class.h"
#include "core/rules/facts.h"
#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

constexpr RuleInfo kRules[] = {
    {L"active.cpu.computation", Category::Processor, L"CPU computation errors under load (active test)",
     L"active.cpu.computation_errors, active.cpu.units_verified",
     L"Any wrong result = confirmed; none = OK", L"Known answers compiled into the program (exact IEEE 754 and integer arithmetic)"},
    {L"active.cpu.clock", Category::Processor, L"CPU clock under sustained load (active test)",
     L"active.cpu.clock_drop_pct, active.cpu.limited_share_pct",
     L"Limited in >= 50 % of samples and clock drop >= 10 % = possible; limited without a drop = info",
     L"% Performance Limit counter (Microsoft); Heuristic"},
    {L"active.cpu.temperature", Category::Thermal, L"Temperature during the CPU load (active test)",
     L"active.cpu.stopped_by_temperature, active.cpu.max_zone_c, active.cpu.zone_limit_c",
     L"Stopped by the guard (zone >= ACPI critical trip - 5 \u00b0C, or 90 \u00b0C) = possible; otherwise info",
     L"ACPI _CRT trip point; Heuristic default"},
    {L"active.memory.patterns", Category::Memory, L"Memory pattern mismatches (active test, user space)",
     L"active.memory.mismatches, active.memory.tested_mb", L"Any mismatch = confirmed; none = OK (tested part only)",
     L"Write-then-verify of known patterns"},
    {L"active.disk.read-speed", Category::Storage, L"Disk sequential read speed against its class (active test)",
     L"active.disk.seq_read_mbps, active.disk.class, active.disk.file_mb",
     L"Below the class floor (HDD 35, SATA SSD 150, NVMe 500 MB/s) = possible; unknown class = info",
     L"SATA / PCIe link rates and data-sheet ranges; Heuristic floor"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

void cpuComputation(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto errors = f.number(fact::kActiveCpuErrors);
    const auto units = f.number(fact::kActiveCpuUnits);
    if (!errors.present() || !units.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({errors.property, units.property});
    const auto end = f.text(fact::kActiveEnd);
    if (end.present()) p.evidence.push_back(evidenceOf(*end.property));
    if (errors.value > 0) {
        p.status = Status::Confirmed;
        p.title = L"The processor computed wrong results under load (" + num(errors.value) + L" of " + num(units.value) + L")";
        p.explanation = L"Every work unit has one correct answer, and this processor returned a different one. That is a "
                        L"computation error: the processor, its power delivery or its cooling is not stable at full load. "
                        L"Overclocking or undervolting is the most common cause.";
        p.recommendation = L"Return any overclock or undervolt to default settings, check cooling, and run the test again. "
                           L"If errors persist at default settings, the processor or motherboard may be faulty.";
        const auto first = f.text(L"active.cpu.first_error");
        if (first.present()) p.evidence.push_back(evidenceOf(*first.property));
    } else if (units.value > 0) {
        p.status = Status::Ok;
        p.title = L"No computation errors under sustained load (" + num(units.value) + L" work units checked)";
        p.explanation = L"Every work unit on every logical processor returned its known correct answer.";
    } else {
        out.push_back(unavailableFinding(rule(L"active.cpu.computation"), c, L"CPU computation check",
                                         L"no work unit finished before the test stopped", units.property));
        return;
    }
    out.push_back(makeFinding(rule(L"active.cpu.computation"), c, std::move(p)));
}

void cpuClock(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto drop = f.number(fact::kActiveCpuClockDropPct);
    const auto limited = f.number(fact::kActiveCpuLimitedSharePct);
    if (!drop.present() && !drop.unavailable() && !limited.present() && !limited.unavailable()) return;
    if (noteUnavailable(limited, rule(L"active.cpu.clock"), c, L"Performance limit during the load", out)) return;
    if (!limited.present()) return;
    FindingParts p;
    const auto start = f.number(fact::kActiveCpuStartMhz);
    const auto sustained = f.number(fact::kActiveCpuSustainedMhz);
    const auto lowest = f.number(fact::kActiveCpuLimitMinPct);
    p.evidence = evidenceFrom({limited.property, lowest.property, drop.property, start.property, sustained.property});
    const bool isLimited = limited.value >= threshold::kActiveCpuLimitedSharePct;
    const bool dropped = drop.present() && drop.value >= threshold::kActiveCpuClockDropPct;
    if (isLimited && dropped) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Bottleneck};
        p.title = L"The processor slowed down by " + num(drop.value) + L" % under sustained load";
        p.explanation = L"Windows reported the processor as limited for " + num(limited.value) +
                        L" % of the test, and its clock fell from the start of the load. Common causes are heat "
                        L"(dust, dried thermal paste, blocked vents), a power limit, or a power plan that caps "
                        L"the processor. This is an observation, not proof of a fault: many laptops are designed "
                        L"to run like this.";
        p.recommendation = L"Clean the vents and fans, make sure the computer is plugged in and on a balanced or high "
                           L"performance plan, and compare with the manufacturer's expected performance.";
    } else if (isLimited) {
        p.status = Status::Info;
        p.title = L"Windows reported the processor as limited during the load, without a clear clock drop";
        p.explanation = L"The performance limit was below 100 % for " + num(limited.value) +
                        L" % of the test. The clock stayed close to its starting value, so the limit did not cost much speed.";
    } else {
        p.status = Status::Ok;
        p.title = L"The processor held its clock under sustained load";
        p.explanation = L"Windows did not report the processor as limited for most of the test.";
    }
    out.push_back(makeFinding(rule(L"active.cpu.clock"), c, std::move(p)));
}

void cpuTemperature(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto hot = f.flag(fact::kActiveCpuStoppedHot);
    if (!hot.present()) return;
    const auto zone = f.number(fact::kActiveCpuMaxZoneC);
    const auto limit = f.number(fact::kActiveCpuZoneLimitC);
    FindingParts p;
    p.evidence = evidenceFrom({hot.property, zone.property, limit.property});
    if (hot.value) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Maintenance};
        p.title = L"The load was stopped because a temperature sensor reached " + (zone.present() ? num(zone.value) + L" \u00b0C" : L"its limit");
        p.explanation = L"A motherboard thermal zone came within 5 \u00b0C of the point at which Windows must shut the "
                        L"computer down (or reached 90 \u00b0C), so the test stopped early to protect it. The cooling may "
                        L"not keep up with a sustained load.";
        p.recommendation = L"Clean dust from vents and fans and check that all fans spin. Do not repeat the test until the "
                           L"cooling has been checked.";
    } else if (zone.present()) {
        p.status = Status::Info;
        p.title = L"Hottest motherboard thermal zone during the load: " + num(zone.value) + L" \u00b0C";
        p.explanation = L"ACPI thermal zones are motherboard sensors chosen by the manufacturer; they are not the "
                        L"processor's own temperature, which this tool cannot read without installing a driver.";
    } else {
        out.push_back(unavailableFinding(rule(L"active.cpu.temperature"), c, L"Temperature during the load",
                                         zone.unavailable() ? zone.reason + L". The CPU die temperature cannot be read "
                                                                            L"without a kernel driver, which this tool never installs."
                                                            : L"no temperature sensor was readable",
                                         zone.property));
        return;
    }
    out.push_back(makeFinding(rule(L"active.cpu.temperature"), c, std::move(p)));
}

void memoryPatterns(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto bad = f.number(fact::kActiveMemMismatches);
    const auto mb = f.number(fact::kActiveMemTestedMb);
    if (!bad.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({bad.property, mb.property});
    const auto end = f.text(fact::kActiveEnd);
    if (end.present()) p.evidence.push_back(evidenceOf(*end.property));
    const bool complete = end.present() && end.value == active::endText(active::TestEnd::Completed);
    if (bad.value > 0) {
        p.status = Status::Confirmed;
        p.title = L"Memory returned wrong data (" + num(bad.value) + L" mismatches)";
        p.explanation = L"Values written to memory came back different. That is a real memory error: a faulty memory "
                        L"module, unstable memory settings (XMP/EXPO overclock, timings, voltage) or a motherboard problem.";
        p.recommendation = L"Set memory to its default (JEDEC) settings in the BIOS/UEFI and test again. Then run Windows "
                           L"Memory Diagnostic or MemTest86 and test one module at a time to find the faulty one.";
    } else {
        p.status = complete ? Status::Ok : Status::Info;
        p.title = (complete ? L"No memory errors in " : L"No memory errors before the test stopped, in ") +
                  (mb.present() ? num(mb.value) + L" MB" : std::wstring(L"the memory")) + L" tested";
        p.explanation = L"Every pattern read back exactly as written. Only the memory Windows gave this program was "
                        L"tested; this does not replace Windows Memory Diagnostic or MemTest86, which test nearly all memory.";
    }
    out.push_back(makeFinding(rule(L"active.memory.patterns"), c, std::move(p)));
}

void diskReadSpeed(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto seq = f.number(fact::kActiveDiskSeqMbps);
    if (noteUnavailable(seq, rule(L"active.disk.read-speed"), c, L"Sequential read speed", out)) return;
    if (!seq.present()) return;
    const auto cls = f.text(fact::kActiveDiskClass);
    const auto mb = f.number(fact::kActiveDiskFileMb);
    FindingParts p;
    p.evidence = evidenceFrom({seq.property, cls.property, mb.property});
    active::DiskClass k = active::DiskClass::Unknown;
    for (auto candidate : {active::DiskClass::Hdd, active::DiskClass::SataSsd, active::DiskClass::Nvme})
        if (cls.present() && cls.value == active::diskClassName(candidate)) k = candidate;
    const auto ball = active::ballpark(k);
    const bool judgeable = mb.present() && mb.value >= threshold::kDiskJudgeMinFileMB;
    if (!ball || !judgeable) {
        p.status = Status::Info;
        p.title = L"Sequential read: " + num(seq.value) + L" MB/s";
        p.explanation = !ball ? L"The kind of disk is not known (or no single speed range describes it), so the speed is "
                                L"shown without a comparison."
                              : L"The test file was too small to judge the speed against the disk's class.";
    } else if (seq.value < ball->floorMBps) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Bottleneck};
        p.title = L"Sequential read of " + num(seq.value) + L" MB/s is far below what a " + cls.value + L" usually reaches";
        p.explanation = L"Drives of this class typically read " + num(ball->typicalLowMBps) + L" to " +
                        num(ball->typicalHighMBps) + L" MB/s. Possible causes: other programs or an antivirus scan using "
                        L"the disk, a nearly full or failing drive, a slow link or port, or power saving. This is a "
                        L"rough comparison, not a measurement of a fault.";
        p.recommendation = L"Close other programs and run the test again. If it stays slow, check the drive's health "
                           L"(Storage tab), its connection, and the storage driver.";
    } else {
        p.status = Status::Ok;
        p.title = L"Sequential read of " + num(seq.value) + L" MB/s is in the range expected for a " + cls.value;
        p.explanation = L"Drives of this class typically read " + num(ball->typicalLowMBps) + L" to " +
                        num(ball->typicalHighMBps) + L" MB/s; this test reads with four requests in flight, so results "
                        L"below data-sheet figures are normal.";
    }
    out.push_back(makeFinding(rule(L"active.disk.read-speed"), c, std::move(p)));
}

}  // namespace

std::span<const RuleInfo> activeTestRules() { return kRules; }

void evaluateActiveTests(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        if (!active::isActiveTestComponent(c)) continue;
        const Facts f(c);
        if (c.id == active::kCpuLoadId) {
            cpuComputation(c, f, out);
            cpuClock(c, f, out);
            cpuTemperature(c, f, out);
        } else if (c.id == active::kMemoryId) {
            memoryPatterns(c, f, out);
        } else if (c.id == active::kDiskId) {
            diskReadSpeed(c, f, out);
        }
    }
}

}  // namespace pchc::rules
