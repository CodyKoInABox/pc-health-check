#include "core/memory/diagnostics.h"
#include "core/memory/memory_report.h"
#include "core/overview/labels.h"
#include "core/rules/rules.h"
#include "test_support.h"

#include <cwchar>

using namespace pchc;
using namespace pchc::memory;

namespace {

constexpr std::uint64_t kGiB = 1024ull * 1024 * 1024;

SmbiosMemoryDevice module(const wchar_t* slot, const wchar_t* bank, std::uint64_t gib, const wchar_t* part = L"CMK16GX4M2B3200C16") {
    SmbiosMemoryDevice d;
    d.deviceLocator = slot;
    d.bankLocator = bank;
    d.populated = gib > 0;
    d.sizeBytes = gib * kGiB;
    if (gib == 0) return d;
    d.manufacturer = L"Corsair";
    d.partNumber = part;
    d.formFactor = L"DIMM";
    d.memoryType = L"DDR4";
    d.speedMTs = 3200;
    d.configuredSpeedMTs = 2133;
    d.rank = 1;
    d.configuredVoltageMv = 1200;
    d.ecc = false;
    return d;
}

events::EventRecord diagEvent(std::uint32_t id, std::int64_t t, std::vector<std::pair<std::wstring, std::wstring>> data = {}) {
    events::EventRecord r;
    r.provider = kMemoryDiagnosticsProvider;
    r.eventId = id;
    r.timeUnixMs = t;
    r.data = std::move(data);
    return r;
}

MemoryRaw desktop() {
    MemoryRaw r;
    SmbiosMemoryArray a;
    a.use = L"System memory";
    a.deviceSlots = 4;
    r.smbios = SmbiosMemory{{a},
                            {module(L"DIMM_A1", L"BANK 0", 0), module(L"DIMM_A2", L"BANK 1", 8), module(L"DIMM_B1", L"BANK 2", 0),
                             module(L"DIMM_B2", L"BANK 3", 8)}};
    r.installedKB = 16ull * 1024 * 1024;
    r.performance = PerformanceInfo{16 * kGiB - 300ull * 1024 * 1024, 9 * kGiB, 18 * kGiB, 12 * kGiB};
    r.pagingFiles = std::vector<std::wstring>{L"?:\\pagefile.sys"};
    r.pageFileUsage = std::vector<PageFileUsage>{{L"C:\\pagefile.sys", 2432, 120, 800}};
    r.diagnosticEvents = std::vector<events::EventRecord>{diagEvent(1201, 1765000000000), diagEvent(1101, 1765000000000, {{L"NumBadPages", L"0"}})};
    return r;
}

const Component* component(const MemoryReport& r, std::wstring_view id) {
    for (const Component& c : r.components)
        if (c.id == id) return &c;
    return nullptr;
}
const Value* value(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p.value;
    return nullptr;
}
const Finding* findingFor(const std::vector<Finding>& fs, std::wstring_view rule) {
    for (const Finding& f : fs)
        if (f.ruleId == rule) return &f;
    return nullptr;
}

}  // namespace

TEST_CASE("memory report: one component per populated module with its SMBIOS details") {
    const MemoryReport r = buildMemoryReport(desktop());
    const Component* m0 = component(r, L"memory/module/0");
    const Component* m1 = component(r, L"memory/module/1");
    CHECK(m0 && m1 && !component(r, L"memory/module/2"));
    CHECK(m0->name == L"Module DIMM_A2 / BANK 1");
    CHECK(formatValue(*value(*m0, L"memory.module_part_number")) == L"CMK16GX4M2B3200C16");
    CHECK(std::get<double>(*value(*m0, L"memory.module_size_gib")) == 8.0);
    CHECK(std::get<std::int64_t>(*value(*m0, L"memory.module_rated_mts")) == 3200);
    CHECK(std::get<std::int64_t>(*value(*m0, L"memory.module_configured_mts")) == 2133);
    CHECK(value(*m0, L"memory.rated_mhz") == nullptr);  // The overview owns the rule facts.
}

TEST_CASE("memory report: layout, channels and matched modules") {
    const MemoryReport r = buildMemoryReport(desktop());
    const Component* l = component(r, L"memory/layout");
    CHECK(l && std::get<std::int64_t>(*value(*l, L"memory.modules_installed")) == 2);
    CHECK(std::get<std::int64_t>(*value(*l, L"memory.slots_total")) == 4);
    CHECK(formatValue(*value(*l, L"memory.empty_slots")) == L"DIMM_A1 / BANK 0, DIMM_B1 / BANK 2");
    CHECK(formatValue(*value(*l, L"memory.channel_layout")) == L"Dual channel likely (channels A, B)");
    CHECK(std::get<bool>(*value(*l, L"memory.modules_matched")));
    const Finding* f = findingFor(r.findings, L"memory.channels");
    CHECK(f && f->status == Status::Info);
    CHECK(!findingFor(r.findings, L"memory.mixed-modules"));
}

TEST_CASE("memory report: both modules on one channel is a possible bottleneck; mixed kits are noted") {
    MemoryRaw raw = desktop();
    raw.smbios->devices = {module(L"DIMM_A1", L"BANK 0", 8), module(L"DIMM_A2", L"BANK 1", 16, L"F4-3200C16-16GVK"),
                           module(L"DIMM_B1", L"BANK 2", 0), module(L"DIMM_B2", L"BANK 3", 0)};
    const MemoryReport r = buildMemoryReport(raw);
    const Finding* f = findingFor(r.findings, L"memory.channels");
    CHECK(f && f->status == Status::Possible && f->tags.has(Tag::Bottleneck));
    const Finding* mixed = findingFor(r.findings, L"memory.mixed-modules");
    CHECK(mixed && mixed->status == Status::Info && mixed->evidence.size() == 2);
}

TEST_CASE("memory report: commit, peak, hardware reserved and page file") {
    const MemoryReport r = buildMemoryReport(desktop());
    const Component* c = component(r, L"memory/commit");
    CHECK(c && std::get<double>(*value(*c, L"memory.commit_used_gib")) == 9.0);
    CHECK(std::get<double>(*value(*c, L"memory.commit_peak_pct")) == 66.7);
    CHECK(std::get<std::int64_t>(*value(*c, L"memory.hardware_reserved_mib")) == 300);
    CHECK(formatValue(*value(*c, L"memory.pagefile_config")) == L"Automatic (Windows manages all drives)");
    CHECK(formatValue(*value(*c, L"memory.pagefile_usage")) == L"C:\\pagefile.sys: 120 of 2432 MB in use (peak 800 MB)");
    CHECK(value(*c, L"memory.commit_pct") == nullptr);  // The overview owns the rule fact.
    CHECK(!findingFor(r.findings, L"memory.commit-peak") && !findingFor(r.findings, L"memory.hardware-reserved") &&
          !findingFor(r.findings, L"memory.no-pagefile"));

    MemoryRaw tight = desktop();
    tight.performance = PerformanceInfo{14 * kGiB, 9 * kGiB, 18 * kGiB, 17 * kGiB};
    tight.pagingFiles = std::vector<std::wstring>{};
    const MemoryReport t = buildMemoryReport(tight);
    CHECK(findingFor(t.findings, L"memory.commit-peak") && findingFor(t.findings, L"memory.commit-peak")->status == Status::Possible);
    CHECK(findingFor(t.findings, L"memory.hardware-reserved") && findingFor(t.findings, L"memory.hardware-reserved")->status == Status::Info);
    CHECK(findingFor(t.findings, L"memory.no-pagefile") && findingFor(t.findings, L"memory.no-pagefile")->status == Status::Possible);
}

TEST_CASE("memory report: a fixed page file far smaller than RAM is a possible misconfiguration") {
    MemoryRaw raw = desktop();
    raw.performance = PerformanceInfo{32 * kGiB, 9 * kGiB, 33 * kGiB, 12 * kGiB};
    raw.pagingFiles = std::vector<std::wstring>{L"C:\\pagefile.sys 512 1024"};
    const MemoryReport small = buildMemoryReport(raw);  // Keep the report alive while `f` points into it.
    const Finding* f = findingFor(small.findings, L"memory.pagefile-small");
    CHECK(f && f->status == Status::Possible && f->tags.has(Tag::Misconfiguration));

    raw.pagingFiles = std::vector<std::wstring>{L"C:\\pagefile.sys 4096 8192"};
    CHECK(!findingFor(buildMemoryReport(raw).findings, L"memory.pagefile-small"));
    raw.pagingFiles = std::vector<std::wstring>{L"C:\\pagefile.sys 0 0"};  // System managed: Windows sizes it.
    CHECK(!findingFor(buildMemoryReport(raw).findings, L"memory.pagefile-small"));
}

TEST_CASE("memory report: diagnostic results feed the rule, failures without counts still confirm") {
    auto ruleStatus = [](const MemoryRaw& raw) {
        Report report;
        report.components = buildMemoryReport(raw).components;
        const auto findings = rules::evaluateRules(report);
        const Finding* f = findingFor(findings, L"memory.diagnostic-errors");
        return f ? f->status : Status::Info;
    };
    CHECK(ruleStatus(desktop()) == Status::Ok);
    MemoryRaw failed = desktop();
    failed.diagnosticEvents = std::vector<events::EventRecord>{diagEvent(1202, 1765000000000)};
    CHECK(ruleStatus(failed) == Status::Confirmed);
    MemoryRaw never = desktop();
    never.diagnosticEvents = std::vector<events::EventRecord>{};
    CHECK(ruleStatus(never) == Status::Unavailable);
    const MemoryReport r = buildMemoryReport(never);
    CHECK(std::get<Unavailable>(*value(*component(r, L"memory/diagnostics"), L"memory.diagnostic_errors")).reason.find(L"not been run") !=
          std::wstring::npos);
}

TEST_CASE("memory report: values the system does not track are not shown as zero") {
    MemoryRaw raw = desktop();
    raw.performance = PerformanceInfo{16 * kGiB, 4 * kGiB, 16 * kGiB, 0};  // No peak tracking.
    raw.pageFileUsage = std::vector<PageFileUsage>{{L"c:\\pagefile.sys", 0, 0, 0}};
    raw.smbios->devices.clear();
    const MemoryReport r = buildMemoryReport(raw);
    const Component* c = component(r, L"memory/commit");
    CHECK(!isAvailable(*value(*c, L"memory.commit_peak_gib")) && value(*c, L"memory.commit_peak_pct") == nullptr);
    CHECK(formatValue(*value(*c, L"memory.pagefile_usage")) == L"c:\\pagefile.sys: size not reported");
    CHECK(!isAvailable(*value(*component(r, L"memory/layout"), L"memory.modules_installed")));
    CHECK(!isAvailable(*value(*component(r, L"memory/layout"), L"memory.empty_slots")));
}

TEST_CASE("memory report: read failures keep their reasons") {
    MemoryRaw raw;
    raw.smbios = Result<SmbiosMemory>::fail(L"no SMBIOS");
    raw.installedKB = Result<std::uint64_t>::fail(L"no installed size");
    raw.performance = Result<PerformanceInfo>::fail(L"no perf info");
    raw.pagingFiles = Result<std::vector<std::wstring>>::fail(L"no key");
    raw.pageFileUsage = Result<std::vector<PageFileUsage>>::fail(L"no WMI");
    raw.diagnosticEvents = Result<std::vector<events::EventRecord>>::fail(L"no log");
    const MemoryReport r = buildMemoryReport(raw);
    CHECK(std::get<Unavailable>(*value(*component(r, L"memory/layout"), L"memory.modules_installed")).reason == L"no SMBIOS");
    const Component* c = component(r, L"memory/commit");
    CHECK(std::get<Unavailable>(*value(*c, L"memory.commit_used_gib")).reason == L"no perf info");
    CHECK(std::get<Unavailable>(*value(*c, L"memory.hardware_reserved_mib")).reason == L"no installed size");
    CHECK(std::get<Unavailable>(*value(*c, L"memory.pagefile_config")).reason == L"no key");
    CHECK(std::get<Unavailable>(*value(*component(r, L"memory/diagnostics"), L"memory.diagnostic_errors")).reason == L"no log");
    CHECK(r.findings.empty());
}

TEST_CASE("memory report: every property the report emits has a display label") {
    MemoryRaw tight = desktop();
    tight.performance = PerformanceInfo{14 * kGiB, 9 * kGiB, 18 * kGiB, 17 * kGiB};
    MemoryRaw failed = desktop();
    failed.diagnosticEvents = std::vector<events::EventRecord>{diagEvent(1202, 1), diagEvent(1102, 1, {{L"NumBadPages", L"3"}, {L"NumPagesUnTested", L"9"}})};
    for (const MemoryRaw& raw : {desktop(), tight, failed})
        for (const Component& c : buildMemoryReport(raw).components)
            for (const Property& p : c.properties) {
                const bool labelled = overview::propertyLabel(p.key) != p.key;
                CHECK(labelled);
                if (!labelled) std::wprintf(L"    unlabelled key: %ls\n", p.key.c_str());
            }
}

TEST_CASE("memory report: a commit peak above today's limit says the limit was reached") {
    // Real PC: peak 54.3 GiB against a 47.9 GiB limit (system-managed page file that grew and shrank).
    MemoryRaw raw = desktop();
    raw.performance = PerformanceInfo{32 * kGiB, 38 * kGiB, 48 * kGiB, 54 * kGiB};
    const MemoryReport r = buildMemoryReport(raw);
    const Finding* f = findingFor(r.findings, L"memory.commit-peak");
    CHECK(f && f->status == Status::Possible);
    if (f) CHECK(f->title.find(L"reached its limit") != std::wstring::npos && f->explanation.find(L"grew the page file") != std::wstring::npos);
}

TEST_CASE("memory report: a kit running below the speed in its part number is a possible XMP setting") {
    // Real PC: four Kingston HyperX KHX2933C15D4/8GX at 2400 MT/s (SMBIOS rated and configured both 2400).
    MemoryRaw raw = desktop();
    for (auto& d : raw.smbios->devices) {
        if (!d.populated.value_or(false)) continue;
        d.partNumber = L"KHX2933C15D4/8GX";
        d.speedMTs = 2400;
        d.configuredSpeedMTs = 2400;
    }
    const MemoryReport r = buildMemoryReport(raw);
    const Finding* f = findingFor(r.findings, L"memory.xmp-speed");
    CHECK(f && f->status == Status::Possible && f->tags.has(Tag::Misconfiguration) && f->evidence.size() == 2);
    if (f) CHECK(f->title == L"Memory runs at 2400 MT/s; its part number is a 2933 MT/s kit (XMP / EXPO probably off)");

    MemoryRaw atSpeed = raw;
    for (auto& d : atSpeed.smbios->devices) d.configuredSpeedMTs = 2933;
    CHECK(!findingFor(buildMemoryReport(atSpeed).findings, L"memory.xmp-speed"));

    MemoryRaw unknownPart = raw;
    unknownPart.smbios->devices[1].partNumber = L"9905702-017.A00G";  // One module that does not tell: no claim.
    CHECK(!findingFor(buildMemoryReport(unknownPart).findings, L"memory.xmp-speed"));
}
