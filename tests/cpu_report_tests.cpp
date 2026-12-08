#include "core/cpu/cpu_report.h"
#include "core/overview/labels.h"
#include "core/rules/rules.h"

#include <cwchar>
#include "test_support.h"

using namespace pchc;
using namespace pchc::cpu;

namespace {

std::uint32_t pack(const char* s) {
    std::uint32_t v = 0;
    for (int i = 0; i < 4 && s[i]; ++i) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(s[i])) << (8 * i);
    return v;
}

CpuidDump intel(bool hypervisor) {
    CpuidDump d;
    d.entries.push_back({0, 0, {0x16, pack("Genu"), pack("ntel"), pack("ineI")}});
    const std::uint32_t ecx = (0x7FFAFBFFu & ~(hypervisor ? 0x20u : 0u)) | (hypervisor ? 0x80000000u : 0u);
    d.entries.push_back({1, 0, {0x000906EA, 0, ecx, 0xBFEBFBFF}});
    d.entries.push_back({0x16, 0, {3700, 4700, 100, 0}});
    d.entries.push_back({0x80000000u, 0, {0x80000004u, 0, 0, 0}});
    d.entries.push_back({0x80000001u, 0, {0, 0, 0x121, 0x2C100800}});
    std::string b = "Intel(R) Core(TM) i7-8700K CPU @ 3.70GHz";
    b.resize(48, '\0');
    for (std::uint32_t leaf = 0; leaf < 3; ++leaf) {
        const char* p = b.data() + leaf * 16;
        d.entries.push_back({0x80000002u + leaf, 0, {pack(p), pack(p + 4), pack(p + 8), pack(p + 12)}});
    }
    if (hypervisor) d.entries.push_back({0x40000000u, 0, {0x40000006u, pack("Micr"), pack("osof"), pack("t Hv")}});
    return d;
}

Topology sixCores() {
    Topology t;
    t.packages = 1, t.cores = 6, t.logical = 12, t.numaNodes = 1, t.smt = true;
    t.caches = {{1, CacheType::Data, 32768, 64, 8, 6}, {1, CacheType::Instruction, 32768, 64, 8, 6},
                {2, CacheType::Unified, 262144, 64, 4, 6}, {3, CacheType::Unified, 12582912, 64, 16, 1}};
    return t;
}

CpuRaw healthy() {
    CpuRaw r;
    r.cpuid = intel(false);
    r.topology = sixCores();
    r.microcode = std::vector<std::uint8_t>{0, 0, 0, 0, 0xF4, 0, 0, 0};
    r.powerInfoMaxMHz = 3700u;
    r.perf = std::vector<PerfSample>{{110.0, 100.0, 3700.0, 8.0}, {120.0, 100.0, 3700.0, 12.0}};
    r.perfIntervalMs = 500;
    r.virtualizationFirmwareEnabled = true;
    r.acpiZones = std::vector<AcpiZone>{{L"ACPI\\ThermalZone\\TZ00_0", 3132}, {L"ACPI\\ThermalZone\\TZ01_0", 2732}};
    r.powerPlan = PowerPlan{L"381b4222-f694-41f0-9685-ff5bb260df2e", std::wstring(L"Balanced")};
    r.onAc = true;
    return r;
}

const Component* component(const CpuReport& r, std::wstring_view id) {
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

TEST_CASE("cpu report: identity, topology, caches and clocks of a healthy desktop") {
    const CpuReport r = buildCpuReport(healthy());
    const Component* c = component(r, L"cpu/processor");
    CHECK(c && c->category == Category::Processor && c->name == L"Processor");
    CHECK(formatValue(*value(*c, L"cpu.name")) == L"Intel(R) Core(TM) i7-8700K CPU @ 3.70GHz");
    CHECK(formatValue(*value(*c, L"cpu.signature")) == L"Family 6, model 158, stepping 10 (0x906EA)");
    CHECK(formatValue(*value(*c, L"cpu.microcode")) == L"0xF4");
    CHECK(std::get<std::int64_t>(*value(*c, L"cpu.cores")) == 6 && std::get<std::int64_t>(*value(*c, L"cpu.threads")) == 12);
    CHECK(value(*c, L"cpu.performance_cores") == nullptr);  // Not hybrid.
    CHECK(formatValue(*value(*c, L"cpu.cache_l1d")) == L"6 \u00d7 32 KB (8-way, 64-byte lines)");
    CHECK(value(*c, L"cpu.cache_l3") && value(*c, L"cpu.cache_l2") && value(*c, L"cpu.cache_l1i"));
    CHECK(std::get<std::int64_t>(*value(*c, L"cpu.base_mhz")) == 3700);
    CHECK(std::get<std::int64_t>(*value(*c, L"cpu.max_boost_mhz")) == 4700);
    CHECK(std::get<std::int64_t>(*value(*c, L"cpu.effective_mhz")) == 4255);  // 3700 x 1.15
    CHECK(std::get<double>(*value(*c, L"cpu.utilization_pct")) == 10.0);
    CHECK(std::get<bool>(*value(*c, L"cpu.thermal_throttling_observed")) == false);
    CHECK(std::get<bool>(*value(*c, L"cpu.virtualization_supported")) && std::get<bool>(*value(*c, L"cpu.virtualization_enabled")));
    CHECK(value(*c, L"cpu.hypervisor") == nullptr);
}

TEST_CASE("cpu report: die temperature is always unavailable, never estimated") {
    const CpuReport r = buildCpuReport(healthy());
    const Value* t = value(*component(r, L"cpu/processor"), L"cpu.temperature_c");
    CHECK(t && !isAvailable(*t) && std::get<Unavailable>(*t).reason.find(L"kernel driver") != std::wstring::npos);
    const Finding* f = findingFor(r.findings, L"cpu.temperature");
    CHECK(f && f->status == Status::Unavailable && f->subject == L"Intel(R) Core(TM) i7-8700K CPU @ 3.70GHz");
}

TEST_CASE("cpu report: ACPI zones are labelled as motherboard zones and implausible values rejected") {
    const CpuReport r = buildCpuReport(healthy());
    const Component* z0 = component(r, L"cpu/acpi-zone/0");
    const Component* z1 = component(r, L"cpu/acpi-zone/1");
    CHECK(z0 && z0->category == Category::Thermal && z0->name.find(L"not the CPU die") != std::wstring::npos);
    CHECK(std::get<double>(*value(*z0, L"acpi.zone_temperature_c")) == 40.1);
    CHECK(z1 && !isAvailable(*value(*z1, L"acpi.zone_temperature_c")));
    const Finding* f = findingFor(r.findings, L"cpu.acpi-thermal-zone");
    CHECK(f && f->status == Status::Info && f->evidence.size() == 2);

    CpuRaw denied = healthy();
    denied.acpiZones = Result<std::vector<AcpiZone>>::fail(L"access denied");
    const CpuReport d = buildCpuReport(denied);
    CHECK(component(d, L"cpu/acpi-zone") && !findingFor(d.findings, L"cpu.acpi-thermal-zone"));
}

TEST_CASE("cpu report: a hypervisor hides virtualization instead of reporting it missing") {
    CpuRaw raw = healthy();
    raw.cpuid = intel(true);
    raw.virtualizationFirmwareEnabled = false;
    const CpuReport r = buildCpuReport(raw);
    const Component* c = component(r, L"cpu/processor");
    CHECK(!isAvailable(*value(*c, L"cpu.virtualization_supported")));
    CHECK(!isAvailable(*value(*c, L"cpu.virtualization_enabled")));
    CHECK(formatValue(*value(*c, L"cpu.hypervisor")) == L"Microsoft Hv");
    const Finding* f = findingFor(r.findings, L"cpu.virtualization");
    CHECK(f && f->status == Status::Info && f->title.find(L"Microsoft Hv") != std::wstring::npos);
}

TEST_CASE("cpu report: virtualization disabled in firmware is an informational finding") {
    CpuRaw raw = healthy();
    raw.virtualizationFirmwareEnabled = false;
    const CpuReport disabled = buildCpuReport(raw);
    const Finding* f = findingFor(disabled.findings, L"cpu.virtualization");
    CHECK(f && f->status == Status::Info && !f->recommendation.empty());
    const CpuReport enabled = buildCpuReport(healthy());
    CHECK(!findingFor(enabled.findings, L"cpu.virtualization"));
}

TEST_CASE("cpu report: failures carry their reasons and the rules see them") {
    CpuRaw raw;
    raw.cpuid = Result<CpuidDump>::fail(L"no CPUID");
    raw.topology = Result<Topology>::fail(L"lpi failed");
    raw.microcode = Result<std::vector<std::uint8_t>>::fail(L"value missing");
    raw.powerInfoMaxMHz = Result<std::uint32_t>::fail(L"power info failed");
    raw.perf = Result<std::vector<PerfSample>>::fail(L"PdhOpenQuery failed");
    raw.virtualizationFirmwareEnabled = Result<bool>::fail(L"unknown");
    raw.acpiZones = std::vector<AcpiZone>{};
    raw.powerPlan = Result<PowerPlan>::fail(L"no plan");
    raw.onAc = Result<bool>::fail(L"unknown");
    Report report;
    CpuReport r = buildCpuReport(raw);
    const Component* c = component(r, L"cpu/processor");
    CHECK(c && c->name == L"Processor");
    CHECK(std::get<Unavailable>(*value(*c, L"cpu.name")).reason == L"no CPUID");
    CHECK(std::get<Unavailable>(*value(*c, L"cpu.microcode")).reason == L"value missing");
    CHECK(std::get<Unavailable>(*value(*c, L"cpu.cores")).reason == L"lpi failed");
    CHECK(std::get<Unavailable>(*value(*c, L"cpu.thermal_throttling_observed")).reason == L"PdhOpenQuery failed");
    CHECK(std::get<Unavailable>(*value(*c, L"cpu.base_mhz")).reason == L"power info failed");
    CHECK(std::get<Unavailable>(*value(*component(r, L"cpu/acpi-zone"), L"acpi.zone_temperature_c")).reason ==
          L"the firmware exposes no ACPI thermal zone");

    report.components = r.components;
    const auto findings = rules::evaluateRules(report);
    const Finding* t = findingFor(findings, L"cpu.thermal-throttling");
    CHECK(t && t->status == Status::Unavailable);
}

TEST_CASE("cpu report: throttling and power-plan rules read the emitted facts") {
    CpuRaw raw = healthy();
    raw.perf = std::vector<PerfSample>{{60.0, 55.0, 3700.0, 90.0}, {62.0, 55.0, 3700.0, 95.0}};
    raw.powerPlan = PowerPlan{L"a1841308-3541-4fab-bc81-f71556f20b4a", std::wstring(L"Power saver")};
    Report report;
    report.components = buildCpuReport(raw).components;
    const auto findings = rules::evaluateRules(report);
    const Finding* t = findingFor(findings, L"cpu.thermal-throttling");
    CHECK(t && t->status == Status::Possible && t->evidence.size() == 2);
    const Finding* p = findingFor(findings, L"config.power-plan");
    CHECK(p && p->status == Status::Possible);
}

TEST_CASE("cpu report: every property the report emits has a display label") {
    CpuRaw hybrid = healthy();
    Topology t = sixCores();
    t.performanceCores = 4, t.efficientCores = 2;
    hybrid.topology = t;
    hybrid.cpuid = intel(true);
    CpuRaw failed = healthy();
    failed.topology = Result<Topology>::fail(L"x");
    for (const CpuRaw& raw : {healthy(), hybrid, failed})
        for (const Component& c : buildCpuReport(raw).components)
            for (const Property& p : c.properties) {
                const bool labelled = overview::propertyLabel(p.key) != p.key;
                CHECK(labelled);
                if (!labelled) std::wprintf(L"    unlabelled key: %ls\n", p.key.c_str());
            }
}

TEST_CASE("cpu report: an empty leaf 16h under a hypervisor says the hypervisor can hide it") {
    // Real PC: i9-9900K with Hyper-V running; leaf 16h read as zeros.
    CpuRaw raw = healthy();
    CpuidDump d = intel(true);
    for (auto& e : d.entries)
        if (e.leaf == 0x16) e.regs = CpuidRegs{};
    raw.cpuid = d;
    const CpuReport r = buildCpuReport(raw);
    const Component* c = component(r, L"cpu/processor");
    const Value* v = c ? value(*c, L"cpu.max_boost_mhz") : nullptr;
    CHECK(v && !isAvailable(*v));
    if (v) CHECK(std::get<Unavailable>(*v).reason.find(L"hypervisor") != std::wstring::npos);
}
