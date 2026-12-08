#include "core/rules/hardware.h"

#include <algorithm>
#include <cmath>

#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

constexpr RuleInfo kRules[] = {
    {L"memory.commit", Category::Memory, L"Commit charge", L"memory.commit_pct",
     L">= 90 % of the commit limit = possible", L"Heuristic"},
    {L"memory.speed-below-rated", Category::Memory, L"Memory speed vs. rated speed",
     L"memory.rated_mhz, memory.configured_mhz", L"Configured speed below the modules' rated speed = possible",
     L"SMBIOS type 17 (Speed vs. Configured Memory Speed)"},
    {L"memory.diagnostic-errors", Category::Memory, L"Windows Memory Diagnostic result",
     L"memory.diagnostic_errors, memory.diagnostic_last_run",
     L"> 0 bad pages, or a failed result, in the newest test = confirmed problem",
     L"MemoryDiagnostics-Results events 1101/1201 (pass), 1102/1202 (hardware errors)"},
    {L"cpu.thermal-throttling", Category::Processor, L"Processor thermal throttling",
     L"cpu.thermal_throttling_observed, cpu.performance_limit_pct",
     L"% Performance Limit < 100 in at least half the samples = possible",
     L"Heuristic; Microsoft defines 100 % as not limited (Processor Information counters)"},
    {L"gpu.pcie-link-width", Category::Graphics, L"Graphics card PCIe link width",
     L"gpu.pcie_link_width, gpu.pcie_max_link_width", L"Current width below the card's maximum = possible",
     L"PCIe link width from the device properties (SetupAPI) or NVML"},
    {L"battery.wear", Category::Battery, L"Battery wear",
     L"battery.design_capacity_mwh, battery.full_charge_capacity_mwh",
     L"wear = 1 - full / design; >= 20 % info, >= 40 % possible, >= 60 % confirmed", L"Battery's own reports; vendor service guidance (80 % rule)"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

template <class T>
bool unavailable(const Fact<T>& fact, std::wstring_view id, const Component& c, const wchar_t* what,
                 std::vector<Finding>& out) {
    return noteUnavailable(fact, rule(id), c, what, out);
}

void commit(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto pct = f.number(fact::kMemCommitPct);
    if (unavailable(pct, L"memory.commit", c, L"Memory commit charge", out) || !pct.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Bottleneck};
    p.evidence = evidenceFrom({pct.property});
    const std::wstring v = num(pct.value) + L" %";
    if (pct.value >= threshold::kCommitPctPossible) {
        p.status = Status::Possible;
        p.title = L"Memory commit is nearly full (" + v + L")";
        p.explanation = L"Programs have promised more memory than the system can back with RAM and the page file. "
                        L"When the limit is hit, programs fail to start or crash. This is a single reading from the "
                        L"moment of the check.";
        p.recommendation = L"Close memory-hungry programs, and if this happens often, add RAM or allow a larger page file.";
    } else {
        p.status = Status::Ok;
        p.title = L"Memory commit has room (" + v + L" of the limit)";
        p.explanation = L"The system is well below its commit limit at the moment of the check.";
    }
    out.push_back(makeFinding(rule(L"memory.commit"), c, std::move(p)));
}

void speed(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto rated = f.number(fact::kMemRatedMhz);
    const auto configured = f.number(fact::kMemConfiguredMhz);
    if (unavailable(rated, L"memory.speed-below-rated", c, L"Memory speed", out)) return;
    if (unavailable(configured, L"memory.speed-below-rated", c, L"Memory speed", out)) return;
    if (!rated.present() || !configured.present() || rated.value <= 0 || configured.value <= 0) return;
    FindingParts p;
    p.tags = TagSet{Tag::Bottleneck, Tag::Misconfiguration};
    p.evidence = evidenceFrom({rated.property, configured.property});
    // SMBIOS speeds are transfer rates (MT/s), which marketing often calls "MHz".
    const std::wstring runs = num(configured.value) + L" MT/s";
    if (configured.value < rated.value) {
        p.status = Status::Possible;
        p.title = L"Memory runs at " + runs + L", below its rated " + num(rated.value) + L" MT/s";
        p.explanation = L"The modules report a higher speed than the one they are set to run at. This often means the "
                        L"XMP / EXPO profile is switched off in the BIOS. It can also be normal: the processor or "
                        L"motherboard may not support the rated speed, or four modules may force a lower speed.";
        p.recommendation = L"Check the BIOS for an XMP / EXPO option; if it is already on, the platform limit applies.";
    } else {
        p.status = Status::Ok;
        p.title = L"Memory runs at the speed its modules report (" + runs + L")";
        p.explanation = L"The configured speed matches the standard (JEDEC) speed the modules report to the firmware. A "
                        L"faster XMP / EXPO profile is not part of that report; the Memory tab checks the part numbers for one.";
    }
    out.push_back(makeFinding(rule(L"memory.speed-below-rated"), c, std::move(p)));
}

void memoryDiagnostic(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto n = f.number(fact::kMemDiagnosticErrors);
    if (unavailable(n, L"memory.diagnostic-errors", c, L"Memory diagnostic result", out) || !n.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({n.property});
    if (const auto when = f.text(fact::kMemDiagnosticLastRun); when.present()) p.evidence.push_back(evidenceOf(*when.property));
    if (n.value > 0) {
        p.status = Status::Confirmed;
        p.title = L"The last Windows Memory Diagnostic found errors";
        p.explanation = L"Windows' own memory test reported errors, which points to faulty RAM (or an unstable "
                        L"overclock or XMP setting). Faulty memory can cause crashes and silent data corruption.";
        p.recommendation = L"Reset any memory overclock and test again; test modules one at a time and replace a faulty one.";
    } else {
        p.status = Status::Ok;
        p.title = L"The last Windows Memory Diagnostic found no errors";
        p.explanation = L"This only covers the time of that test; it does not prove the memory is perfect.";
    }
    out.push_back(makeFinding(rule(L"memory.diagnostic-errors"), c, std::move(p)));
}

void throttling(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto t = f.flag(fact::kCpuThermalThrottling);
    if (unavailable(t, L"cpu.thermal-throttling", c, L"Processor throttling", out) || !t.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Bottleneck};
    p.evidence = evidenceFrom({t.property});
    if (const auto limit = f.number(fact::kCpuPerformanceLimitPct); limit.present()) p.evidence.push_back(evidenceOf(*limit.property));
    if (t.value) {
        p.status = Status::Possible;
        p.title = L"The processor was held below its speed by temperature or power limits";
        p.explanation = L"The processor lowered its speed to stay within a heat or power limit, which makes the "
                        L"computer slower under load. Dust, dried thermal paste or weak cooling are common causes.";
        p.recommendation = L"Clean fans and heatsinks, check that the cooler is seated, and review the power plan.";
    } else {
        p.status = Status::Ok;
        p.title = L"No processor throttling was observed";
        p.explanation = L"The processor was not held back by heat or power limits while the check ran.";
    }
    out.push_back(makeFinding(rule(L"cpu.thermal-throttling"), c, std::move(p)));
}

void pcie(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto width = f.number(fact::kGpuPcieWidth);
    const auto max = f.number(fact::kGpuPcieMaxWidth);
    if (unavailable(width, L"gpu.pcie-link-width", c, L"Graphics PCIe link", out)) return;
    if (unavailable(max, L"gpu.pcie-link-width", c, L"Graphics PCIe link", out)) return;
    if (!width.present() || !max.present() || max.value <= 0) return;
    FindingParts p;
    p.tags = TagSet{Tag::Bottleneck};
    p.evidence = evidenceFrom({width.property, max.property});
    if (width.value < max.value) {
        p.status = Status::Possible;
        p.title = L"The graphics card is linked at x" + num(width.value) + L", below its maximum x" + num(max.value);
        p.explanation = L"The card is connected with fewer PCIe lanes than it supports. A card in a slot wired for "
                        L"fewer lanes, or one that is not fully seated, loses bandwidth. Note: some systems reduce the "
                        L"link while idle to save power, so a reading taken at idle may not reflect load.";
        p.recommendation = L"Reseat the card, use the slot wired for the full width, and re-check while the GPU is busy.";
    } else {
        p.status = Status::Ok;
        p.title = L"The graphics card has its full PCIe link width (x" + num(width.value) + L")";
        p.explanation = L"The card is connected with all the lanes it supports.";
    }
    out.push_back(makeFinding(rule(L"gpu.pcie-link-width"), c, std::move(p)));
}

void batteryWear(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto design = f.number(fact::kBatteryDesignMwh);
    const auto full = f.number(fact::kBatteryFullMwh);
    if (unavailable(design, L"battery.wear", c, L"Battery wear", out)) return;
    if (unavailable(full, L"battery.wear", c, L"Battery wear", out)) return;
    if (!design.present() || !full.present() || design.value <= 0) return;
    // A battery may report slightly more than its design capacity when new: that is zero wear.
    const double wearPct = std::max(0.0, (design.value - full.value) * 100.0 / design.value);
    const double remainingPct = 100.0 - wearPct;
    FindingParts p;
    p.tags = TagSet{Tag::Wear};
    p.evidence = evidenceFrom({design.property, full.property});
    const std::wstring holds = L"The battery holds " + num(std::round(remainingPct)) + L" % of its original capacity";
    if (wearPct >= threshold::kBatteryWearConfirmedPct) {
        p.status = Status::Confirmed;
        p.title = holds + L" (heavily worn)";
        p.explanation = L"Compared with its design capacity, the battery now stores much less energy, so runtime is "
                        L"far shorter than when it was new. Both figures come from the battery itself.";
        p.recommendation = L"Plan to replace the battery.";
    } else if (wearPct >= threshold::kBatteryWearPossiblePct) {
        p.status = Status::Possible;
        p.title = holds + L" (worn)";
        p.explanation = L"The battery has lost a large part of its capacity compared with when it was new, so runtime "
                        L"is noticeably shorter.";
        p.recommendation = L"Consider replacing the battery if runtime is a problem.";
    } else if (wearPct >= threshold::kBatteryWearInfoPct) {
        p.status = Status::Info;
        p.title = holds + L" (some wear)";
        p.explanation = L"Some capacity loss is normal with age and charge cycles.";
    } else {
        p.status = Status::Ok;
        p.title = holds;
        p.explanation = L"The battery is close to its original capacity.";
    }
    out.push_back(makeFinding(rule(L"battery.wear"), c, std::move(p)));
}

}  // namespace

std::span<const RuleInfo> hardwareRules() { return kRules; }

void evaluateHardware(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        const Facts f(c);
        switch (c.category) {
            case Category::Memory:
                commit(c, f, out);
                speed(c, f, out);
                memoryDiagnostic(c, f, out);
                break;
            case Category::Processor: throttling(c, f, out); break;
            case Category::Graphics: pcie(c, f, out); break;
            case Category::Battery: batteryWear(c, f, out); break;
            default: break;
        }
    }
}

}  // namespace pchc::rules
