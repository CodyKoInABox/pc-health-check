#include "core/active/active_report.h"

#include <algorithm>
#include <cmath>

#include "core/active/workload.h"
#include "core/rules/facts.h"
#include "core/rules/thresholds.h"
#include "core/format.h"
#include "core/text.h"

namespace pchc::active {
namespace {

namespace fact = rules::fact;

constexpr const wchar_t* kSrcTest = L"Active test (PC Health Check)";
constexpr const wchar_t* kSrcPdh = L"Performance counters: Processor Information(_Total)";
constexpr const wchar_t* kSrcZones = L"WMI MSAcpi_ThermalZoneTemperature (motherboard sensors, not the CPU die)";
constexpr const wchar_t* kSrcMemory = L"Active test: this program's own memory (VirtualAlloc)";
constexpr const wchar_t* kSrcDisk = L"Active test: temporary file, unbuffered reads (FILE_FLAG_NO_BUFFERING)";

double round1(double v) { return std::round(v * 10.0) / 10.0; }

struct Builder {
    Component c;
    Builder(const wchar_t* id, Category cat, std::wstring name) {
        c.id = id;
        c.category = cat;
        c.name = L"Active test: " + std::move(name);
    }
    void add(const wchar_t* key, Value v, const wchar_t* unit, const std::wstring& source) {
        c.properties.push_back({key, std::move(v), unit, source});
    }
    void num(const wchar_t* key, const Result<double>& v, const wchar_t* unit, const std::wstring& source) {
        add(key, v ? Value{*v} : Value{Unavailable{v.error()}}, unit, source);
    }
    void integer(const wchar_t* key, std::uint64_t v, const wchar_t* unit, const wchar_t* source) {
        add(key, Value{static_cast<std::int64_t>(v)}, unit, source);
    }
    void text(const wchar_t* key, std::wstring v, const wchar_t* source) { add(key, Value{std::move(v)}, L"", source); }
};

std::wstring endDetail(TestEnd e, const std::wstring& failure) {
    return e == TestEnd::Failed && !failure.empty() ? std::wstring(endText(e)) + L": " + failure : std::wstring(endText(e));
}

std::int64_t toMb(std::uint64_t bytes) { return static_cast<std::int64_t>(bytes / kMiB); }

CollectorRun run(const wchar_t* id, const wchar_t* name, TestEnd end, double seconds, std::wstring message) {
    CollectorRun r;
    r.id = id;
    r.name = name;
    r.outcome = endOutcome(end);
    r.durationMs = static_cast<std::uint32_t>(std::max(0.0, seconds) * 1000.0);
    r.message = std::move(message);
    return r;
}

bool startsWith(std::wstring_view s, std::wstring_view prefix) { return s.substr(0, prefix.size()) == prefix; }

}  // namespace

double clampCpuSeconds(double requested) noexcept {
    if (!(requested > 0)) return kCpuDefaultSeconds;
    return std::clamp(requested, kCpuMinSeconds, kCpuMaxSeconds);
}

std::wstring_view endText(TestEnd e) noexcept {
    switch (e) {
        case TestEnd::Completed: return L"completed";
        case TestEnd::Cancelled: return L"cancelled by the user";
        case TestEnd::TimeLimit: return L"stopped at its time limit";
        case TestEnd::TemperatureLimit: return L"stopped: a temperature reached its limit";
        case TestEnd::Failed: return L"could not run";
    }
    return L"?";
}

RunOutcome endOutcome(TestEnd e) noexcept {
    switch (e) {
        case TestEnd::Completed: return RunOutcome::Completed;
        case TestEnd::Cancelled: return RunOutcome::Cancelled;
        case TestEnd::TimeLimit:
        case TestEnd::TemperatureLimit: return RunOutcome::Partial;
        case TestEnd::Failed: return RunOutcome::Failed;
    }
    return RunOutcome::Failed;
}

Component cpuLoadComponent(const CpuLoadResult& r) {
    Builder b(kCpuLoadId, Category::Processor, L"CPU sustained load");
    b.text(fact::kActiveEnd, endDetail(r.end, r.failure), kSrcTest);
    b.add(L"active.duration_s", Value{round1(r.elapsedSeconds)}, L"s", kSrcTest);
    b.add(L"active.cpu.planned_s", Value{round1(r.plannedSeconds)}, L"s", kSrcTest);
    if (r.end == TestEnd::Failed && r.unitsVerified == 0) return std::move(b.c);
    b.integer(L"active.cpu.threads", r.threads, L"", kSrcTest);
    b.integer(fact::kActiveCpuUnits, r.unitsVerified, L"", L"Known-answer check of every work unit");
    b.integer(fact::kActiveCpuErrors, r.errors, L"", L"Known-answer check of every work unit");
    if (!r.errorSamples.empty()) b.text(L"active.cpu.first_error", r.errorSamples.front(), L"Known-answer check");

    const LoadStats s = summarizeLoad(r.samples);
    b.num(L"active.cpu.idle_mhz", r.idleMHz, L"MHz", kSrcPdh);
    b.num(fact::kActiveCpuStartMhz, s.startMHz, L"MHz", kSrcPdh);
    b.num(fact::kActiveCpuSustainedMhz, s.sustainedMHz, L"MHz", kSrcPdh);
    b.num(fact::kActiveCpuClockDropPct, s.dropPct, L"%", kSrcPdh);
    b.num(fact::kActiveCpuLimitMinPct, s.limitMinPct, L"%", kSrcPdh);
    b.num(fact::kActiveCpuLimitedSharePct, s.limitedSharePct, L"%", kSrcPdh);
    b.num(L"active.cpu.busy_pct", s.busyPct, L"%", kSrcPdh);
    b.integer(L"active.cpu.samples", s.samples, L"", kSrcPdh);
    b.num(fact::kActiveCpuMaxZoneC, s.maxZoneC, L"\u00b0C", kSrcZones);
    b.add(fact::kActiveCpuZoneLimitC, Value{round1(r.zoneLimitC)}, L"\u00b0C",
          r.zoneTripKnown ? L"Lowest ACPI critical trip point minus 5 \u00b0C" : L"Default limit (no trip point reported)");
    b.add(fact::kActiveCpuStoppedHot, Value{r.end == TestEnd::TemperatureLimit}, L"", kSrcZones);
    b.add(L"active.cpu.die_temp",
          Value{Unavailable{L"Reading the CPU's own (die) temperature needs a kernel driver, which this tool never installs"}},
          L"\u00b0C", L"-");
    return std::move(b.c);
}

Component memoryTestComponent(const MemoryTestResult& r) {
    Builder b(kMemoryId, Category::Memory, L"Memory pattern test (user space)");
    b.text(fact::kActiveEnd, endDetail(r.end, r.failure), kSrcTest);
    b.add(L"active.duration_s", Value{round1(r.elapsedSeconds)}, L"s", kSrcTest);
    b.add(L"active.memory.available_mb", Value{toMb(r.availableBytes)}, L"MB", L"GlobalMemoryStatusEx");
    if (r.end == TestEnd::Failed && r.wordsChecked == 0) return std::move(b.c);
    b.add(fact::kActiveMemTestedMb, Value{toMb(r.testedBytes)}, L"MB", kSrcMemory);
    b.integer(L"active.memory.threads", r.threads, L"", kSrcTest);
    std::wstring passes;
    for (const std::wstring& p : r.passesDone) passes += (passes.empty() ? L"" : L", ") + p;
    b.text(L"active.memory.patterns", passes.empty() ? L"none completed" : passes, kSrcTest);
    b.integer(L"active.memory.words_checked", r.wordsChecked, L"", kSrcMemory);
    b.integer(fact::kActiveMemMismatches, r.mismatches, L"", kSrcMemory);
    if (!r.samples.empty()) b.text(L"active.memory.first_mismatch", describeMismatch(r.samples.front()), kSrcMemory);
    b.text(L"active.memory.scope",
           L"Only memory given to this program; memory used by Windows and other programs is not tested. Not a "
           L"replacement for Windows Memory Diagnostic or MemTest86.",
           kSrcTest);
    return std::move(b.c);
}

Component diskReadComponent(const DiskTestResult& r) {
    Builder b(kDiskId, Category::Storage, L"Disk read speed");
    b.text(fact::kActiveEnd, endDetail(r.end, r.failure), kSrcTest);
    b.add(L"active.duration_s", Value{round1(r.elapsedSeconds)}, L"s", kSrcTest);
    b.text(L"active.disk.folder", r.folder, L"GetTempPath");
    b.add(fact::kActiveDiskFileMb, Value{toMb(r.fileBytes)}, L"MB", kSrcTest);
    const auto text = [&](const wchar_t* key, const Result<std::wstring>& v, const wchar_t* src) {
        b.add(key, v ? Value{*v} : Value{Unavailable{v.error()}}, L"", src);
    };
    text(L"active.disk.disk", r.diskName, L"IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS");
    text(L"active.disk.bus_type", r.busType, L"IOCTL_STORAGE_QUERY_PROPERTY");
    text(L"active.disk.media_type", r.mediaType, L"IOCTL_STORAGE_QUERY_PROPERTY");
    const DiskClass cls = r.busType && r.mediaType ? classifyDisk(*r.busType, *r.mediaType)
                          : r.busType          ? classifyDisk(*r.busType, L"")
                                               : DiskClass::Unknown;
    b.text(fact::kActiveDiskClass, std::wstring(diskClassName(cls)), L"Bus type and media type");
    if (const auto ball = ballpark(cls))
        b.text(L"active.disk.class_typical",
               formatDecimal(ball->typicalLowMBps, 0) + L" to " + formatDecimal(ball->typicalHighMBps, 0) + L" MB/s",
               L"Typical data-sheet range (docs/ACTIVE-TESTS.md)");
    if (r.end == TestEnd::Failed && !r.seqMBps) {
        b.add(L"active.disk.temp_file_deleted", Value{r.fileDeleted}, L"", kSrcTest);
        return std::move(b.c);
    }
    b.num(fact::kActiveDiskSeqMbps, r.seqMBps, L"MB/s", L"Sequential read, 1 MiB blocks, 4 in flight, no cache");
    if (r.random) {
        const LatencyStats& s = *r.random;
        constexpr const wchar_t* src = L"Random 4 KiB reads, 1 in flight, no cache";
        b.add(L"active.disk.random_4k_iops", Value{s.iops}, L"reads/s", src);
        b.add(L"active.disk.random_4k_mbps", Value{s.mbps}, L"MB/s", src);
        b.add(L"active.disk.random_4k_median_ms", Value{s.medianMs}, L"ms", src);
        b.add(L"active.disk.random_4k_p99_ms", Value{s.p99Ms}, L"ms", src);
    } else {
        b.add(L"active.disk.random_4k_iops", Value{Unavailable{r.random.error()}}, L"reads/s", L"Random 4 KiB reads");
    }
    if (r.rawSeqMBps)
        b.num(L"active.disk.raw_seq_read_mbps", *r.rawSeqMBps, L"MB/s",
              r.rawVolume.empty() ? std::wstring(L"Raw volume, read-only (GENERIC_READ)") : L"Raw volume " + r.rawVolume + L", read-only");
    b.add(L"active.disk.temp_file_deleted", Value{r.fileDeleted}, L"", kSrcTest);
    return std::move(b.c);
}

CollectorRun cpuLoadRun(const CpuLoadResult& r) {
    std::wstring msg = endDetail(r.end, r.failure);
    if (r.unitsVerified) msg += L"; " + std::to_wstring(r.unitsVerified) + L" work units checked, " + std::to_wstring(r.errors) + L" wrong";
    return run(L"active.cpu-load", L"Active test: CPU sustained load", r.end, r.elapsedSeconds, std::move(msg));
}

CollectorRun memoryTestRun(const MemoryTestResult& r) {
    std::wstring msg = endDetail(r.end, r.failure);
    if (r.testedBytes) msg += L"; " + std::to_wstring(r.testedBytes / kMiB) + L" MB, " + std::to_wstring(r.mismatches) + L" mismatches";
    return run(L"active.memory-patterns", L"Active test: memory patterns", r.end, r.elapsedSeconds, std::move(msg));
}

CollectorRun diskReadRun(const DiskTestResult& r) {
    std::wstring msg = endDetail(r.end, r.failure);
    if (r.seqMBps) msg += L"; " + formatDecimal(*r.seqMBps, 1) + L" MB/s sequential";
    return run(L"active.disk-read", L"Active test: disk read speed", r.end, r.elapsedSeconds, std::move(msg));
}

bool isActiveTestComponent(const Component& c) noexcept { return startsWith(c.id, kComponentPrefix); }
bool isActiveTestFinding(const Finding& f) noexcept { return startsWith(f.ruleId, kRulePrefix); }
bool isActiveTestRun(const CollectorRun& r) noexcept { return startsWith(r.id, kRunPrefix); }

std::wstring_view propertyLabel(std::wstring_view key) noexcept {
    struct Label {
        std::wstring_view key, label;
    };
    static constexpr Label kLabels[] = {
        {L"active.end", L"Result"},
        {L"active.duration_s", L"Ran for"},
        {L"active.cpu.planned_s", L"Planned duration"},
        {L"active.cpu.threads", L"Worker threads (one per logical processor)"},
        {L"active.cpu.units_verified", L"Work units checked against known answers"},
        {L"active.cpu.computation_errors", L"Wrong results (computation errors)"},
        {L"active.cpu.first_error", L"First wrong result"},
        {L"active.cpu.idle_mhz", L"Clock before the load"},
        {L"active.cpu.start_mhz", L"Clock at the start of the load"},
        {L"active.cpu.sustained_mhz", L"Sustained clock (second half)"},
        {L"active.cpu.clock_drop_pct", L"Clock drop under load"},
        {L"active.cpu.limit_min_pct", L"Lowest performance limit"},
        {L"active.cpu.limited_share_pct", L"Time spent limited"},
        {L"active.cpu.busy_pct", L"Average processor use"},
        {L"active.cpu.samples", L"Samples (one per second)"},
        {L"active.cpu.max_zone_c", L"Hottest thermal zone (motherboard)"},
        {L"active.cpu.zone_limit_c", L"Temperature stop limit"},
        {L"active.cpu.stopped_by_temperature", L"Stopped by the temperature guard"},
        {L"active.cpu.die_temp", L"CPU die temperature"},
        {L"active.memory.available_mb", L"Available memory before the test"},
        {L"active.memory.tested_mb", L"Memory tested"},
        {L"active.memory.threads", L"Worker threads"},
        {L"active.memory.patterns", L"Patterns completed"},
        {L"active.memory.words_checked", L"64-bit words checked"},
        {L"active.memory.mismatches", L"Mismatches"},
        {L"active.memory.first_mismatch", L"First mismatch"},
        {L"active.memory.scope", L"What was tested"},
        {L"active.disk.folder", L"Test folder"},
        {L"active.disk.file_mb", L"Temporary file size"},
        {L"active.disk.disk", L"Disk"},
        {L"active.disk.bus_type", L"Bus type"},
        {L"active.disk.media_type", L"Media type"},
        {L"active.disk.class", L"Expected class"},
        {L"active.disk.class_typical", L"Typical sequential read for the class"},
        {L"active.disk.seq_read_mbps", L"Sequential read"},
        {L"active.disk.random_4k_iops", L"Random 4 KiB reads"},
        {L"active.disk.random_4k_mbps", L"Random 4 KiB throughput"},
        {L"active.disk.random_4k_median_ms", L"Random read latency (median)"},
        {L"active.disk.random_4k_p99_ms", L"Random read latency (99th percentile)"},
        {L"active.disk.raw_seq_read_mbps", L"Raw volume sequential read"},
        {L"active.disk.temp_file_deleted", L"Temporary file deleted"},
    };
    for (const Label& l : kLabels)
        if (l.key == key) return l.label;
    return key;
}

void mergeIntoReport(Report& report, Component component, CollectorRun run) {
    std::erase_if(report.components, [&](const Component& c) { return c.id == component.id; });
    std::erase_if(report.runs, [&](const CollectorRun& r) { return r.id == run.id; });
    report.components.push_back(std::move(component));
    report.runs.push_back(std::move(run));
}

}  // namespace pchc::active
