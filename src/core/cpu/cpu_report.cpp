#include "core/cpu/cpu_report.h"

#include <cmath>

#include "core/format.h"
#include "core/rules/facts.h"
#include "core/text.h"

namespace pchc::cpu {
namespace {

namespace fact = rules::fact;

constexpr wchar_t kCpuid[] = L"CPUID instruction";
constexpr wchar_t kLpi[] = L"GetLogicalProcessorInformationEx";
constexpr wchar_t kMicrocodeKey[] = L"Registry: HKLM\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0 (Update Revision)";
constexpr wchar_t kPowerInfo[] = L"CallNtPowerInformation(ProcessorInformation)";
constexpr wchar_t kPdh[] = L"Performance counters: Processor Information(_Total)";
constexpr wchar_t kFeatureApi[] = L"IsProcessorFeaturePresent(PF_VIRT_FIRMWARE_ENABLED)";
constexpr wchar_t kAcpiWmi[] = L"WMI ROOT\\WMI MSAcpi_ThermalZoneTemperature";
constexpr wchar_t kPowerPlanApi[] = L"PowerGetActiveScheme";
constexpr wchar_t kPowerStatusApi[] = L"GetSystemPowerStatus";
constexpr wchar_t kNoDriver[] =
    L"reading the processor's temperature sensor requires a kernel driver, which this program does not ship";

template <class T>
Value valueOf(const Result<T>& r) {
    if (!r) return Unavailable{r.error()};
    return Value(r.value());
}

Property prop(std::wstring key, Value value, std::wstring source, std::wstring unit = L"") {
    return Property{std::move(key), std::move(value), std::move(unit), std::move(source)};
}

Value integer(std::uint64_t v) { return Value(static_cast<std::int64_t>(v)); }

Finding finding(std::wstring ruleId, Category category, Status status, std::wstring subject, std::wstring title,
                std::wstring explanation, std::vector<Evidence> evidence = {}, std::wstring recommendation = L"") {
    Finding f;
    f.ruleId = std::move(ruleId);
    f.category = category;
    f.status = status;
    f.subject = std::move(subject);
    f.title = std::move(title);
    f.explanation = std::move(explanation);
    f.recommendation = std::move(recommendation);
    f.evidence = std::move(evidence);
    return f;
}

std::wstring join(const std::vector<std::wstring>& parts, const wchar_t* sep) {
    std::wstring out;
    for (const std::wstring& p : parts) {
        if (!out.empty()) out += sep;
        out += p;
    }
    return out;
}

std::wstring cacheDetail(const CacheGroup& c) {
    std::wstring s = describeCache(c);
    std::vector<std::wstring> extra;
    if (c.associativity == 0xFF) extra.push_back(L"fully associative");
    else if (c.associativity > 0) extra.push_back(std::to_wstring(c.associativity) + L"-way");
    if (c.lineBytes > 0) extra.push_back(std::to_wstring(c.lineBytes) + L"-byte lines");
    if (!extra.empty()) s += L" (" + join(extra, L", ") + L")";
    return s;
}

void addIdentity(const std::optional<CpuidInfo>& id, const std::wstring& cpuidError, const CpuRaw& raw, Component& c) {
    auto fromId = [&](auto get) -> Value {
        if (!id) return Unavailable{cpuidError};
        return get(*id);
    };
    c.properties.push_back(prop(L"cpu.name", fromId([](const CpuidInfo& i) -> Value {
                                    if (!i.brand) return Unavailable{L"the processor does not report a brand string"};
                                    return *i.brand;
                                }),
                                kCpuid));
    c.properties.push_back(prop(L"cpu.vendor", fromId([](const CpuidInfo& i) -> Value { return i.vendor; }), kCpuid));
    c.properties.push_back(prop(L"cpu.signature", fromId([](const CpuidInfo& i) -> Value {
                                    return L"Family " + std::to_wstring(i.family) + L", model " + std::to_wstring(i.model) +
                                           L", stepping " + std::to_wstring(i.stepping) + L" (" + hex(i.signature) + L")";
                                }),
                                kCpuid));
    Value microcode = Unavailable{cpuidError};
    if (!raw.microcode) microcode = Unavailable{raw.microcode.error()};
    else if (id) microcode = valueOf(microcodeRevision(*raw.microcode, id->vendor));
    c.properties.push_back(prop(L"cpu.microcode", std::move(microcode), kMicrocodeKey));
}

void addTopology(const Result<Topology>& t, Component& c) {
    auto count = [&](const wchar_t* key, auto get) {
        c.properties.push_back(prop(key, t ? integer(get(*t)) : Value(Unavailable{t.error()}), kLpi));
    };
    count(L"cpu.packages", [](const Topology& x) { return x.packages; });
    count(L"cpu.cores", [](const Topology& x) { return x.cores; });
    count(L"cpu.threads", [](const Topology& x) { return x.logical; });
    if (t && (t->performanceCores > 0 || t->efficientCores > 0)) {
        count(L"cpu.performance_cores", [](const Topology& x) { return x.performanceCores; });
        count(L"cpu.efficient_cores", [](const Topology& x) { return x.efficientCores; });
    }
    c.properties.push_back(prop(L"cpu.smt", t ? Value(t->smt) : Value(Unavailable{t.error()}), kLpi));
    count(L"cpu.numa_nodes", [](const Topology& x) { return x.numaNodes; });
    if (!t) {
        c.properties.push_back(prop(L"cpu.caches", Unavailable{t.error()}, kLpi));
        return;
    }
    for (const CacheGroup& g : t->caches)
        if (g.type != CacheType::Trace && g.level >= 1 && g.level <= 4) c.properties.push_back(prop(cacheKey(g), cacheDetail(g), kLpi));
}

void addFeatures(const std::optional<CpuidInfo>& id, const std::wstring& cpuidError, const CpuRaw& raw, Component& c, CpuReport& out) {
    c.properties.push_back(prop(L"cpu.instruction_sets", id ? Value(join(id->features, L", ")) : Value(Unavailable{cpuidError}), kCpuid));

    // VT-x/AMD-V. Under a hypervisor (Hyper-V, VBS, WSL2 on a physical PC, or a virtual machine)
    // the CPUID bit reflects what the hypervisor exposes, not the silicon.
    Value supported = Unavailable{cpuidError};
    if (id) {
        if (id->virtualizationSupported) supported = true;
        else if (id->hypervisorPresent) supported = Unavailable{L"hidden by the running hypervisor"};
        else supported = false;
    }
    c.properties.push_back(prop(L"cpu.virtualization_supported", supported, kCpuid));

    Value enabled = valueOf(raw.virtualizationFirmwareEnabled);
    if (raw.virtualizationFirmwareEnabled && !*raw.virtualizationFirmwareEnabled && id && id->hypervisorPresent)
        enabled = Unavailable{L"not visible while a hypervisor is running; it may be in use by it"};
    c.properties.push_back(prop(L"cpu.virtualization_enabled", enabled, kFeatureApi));

    if (id) {
        c.properties.push_back(prop(L"cpu.hypervisor_present", id->hypervisorPresent, kCpuid));
        if (id->hypervisorPresent)
            c.properties.push_back(prop(L"cpu.hypervisor", id->hypervisorVendor ? Value(*id->hypervisorVendor)
                                                                                 : Value(Unavailable{L"the hypervisor does not identify itself"}),
                                        L"CPUID leaf 40000000h"));
    }

    // One neutral finding, only when the facts are clear.
    const bool* sup = std::get_if<bool>(&supported);
    const bool* en = std::get_if<bool>(&enabled);
    const std::wstring subject = id && id->brand ? *id->brand : std::wstring(L"Processor");
    std::vector<Evidence> ev{{kCpuid, L"virtualization extensions = " + formatValue(supported)},
                             {kFeatureApi, L"enabled in firmware = " + formatValue(enabled)}};
    if (sup && *sup && en && !*en) {
        out.findings.push_back(finding(L"cpu.virtualization", Category::Processor, Status::Info, subject,
                                       L"Hardware virtualization is supported but turned off in the firmware",
                                       L"The processor supports virtualization (Intel VT-x or AMD-V), but the BIOS/UEFI setup has "
                                       L"it disabled. Virtual machines, WSL2 and Windows Sandbox need it; nothing else does.",
                                       std::move(ev),
                                       L"If you need those features, enable \"Intel Virtualization Technology\" or \"SVM Mode\" "
                                       L"in the firmware setup."));
    } else if (id && id->hypervisorPresent) {
        out.findings.push_back(finding(
            L"cpu.virtualization", Category::Processor, Status::Info, subject,
            L"Windows runs on a hypervisor (" + (id->hypervisorVendor ? *id->hypervisorVendor : std::wstring(L"unidentified")) + L")",
            L"\"Microsoft Hv\" appears on physical PCs too, when Hyper-V, Virtualization-based Security (Memory "
            L"integrity), WSL2 or Windows Sandbox is enabled. Any other vendor usually means this Windows runs inside a "
            L"virtual machine, where hardware sensors and some measurements are not available.",
            std::move(ev)));
    }
}

void addClocksAndLoad(const std::optional<CpuidInfo>& id, const std::wstring& cpuidError, const CpuRaw& raw, Component& c) {
    // Base clock: CPUID 16h (Intel), else the power manager's MaxMhz, which Windows documents as
    // the processor's maximum (non-turbo) frequency.
    if (id && id->baseMHz) c.properties.push_back(prop(L"cpu.base_mhz", integer(*id->baseMHz), L"CPUID leaf 16h", L"MHz"));
    else if (raw.powerInfoMaxMHz && *raw.powerInfoMaxMHz > 0)
        c.properties.push_back(prop(L"cpu.base_mhz", integer(*raw.powerInfoMaxMHz), kPowerInfo, L"MHz"));
    else
        c.properties.push_back(prop(L"cpu.base_mhz", Unavailable{raw.powerInfoMaxMHz ? L"not reported" : raw.powerInfoMaxMHz.error()},
                                    kPowerInfo, L"MHz"));

    Value maxMhz = Unavailable{cpuidError};
    if (id && id->maxMHz) maxMhz = integer(*id->maxMHz);
    else if (id && id->hypervisorPresent)  // Hyper-V (also with VBS or WSL2) passes leaf 16h through empty.
        maxMhz = Unavailable{L"CPUID leaf 16h is empty under the running hypervisor, which can hide it"};
    else if (id) maxMhz = Unavailable{L"the processor does not report it (CPUID leaf 16h)"};
    c.properties.push_back(prop(L"cpu.max_boost_mhz", std::move(maxMhz), L"CPUID leaf 16h", L"MHz"));

    const PerfSummary s = raw.perf ? summarizePerf(*raw.perf) : PerfSummary{};
    auto perfValue = [&](const Result<double>& r) -> Value {
        if (!raw.perf) return Unavailable{raw.perf.error()};
        return valueOf(r);
    };
    const std::wstring window = raw.perf ? L" (" + std::to_wstring(s.samples) + L" samples, " +
                                               formatDecimal(s.samples * raw.perfIntervalMs / 1000.0, 1) + L" s)"
                                         : std::wstring();
    const std::wstring src = kPdh + window;
    Value effective = perfValue(s.effectiveMHz);
    if (const double* d = std::get_if<double>(&effective)) effective = static_cast<std::int64_t>(std::llround(*d));
    c.properties.push_back(prop(L"cpu.effective_mhz", std::move(effective), src, L"MHz"));
    c.properties.push_back(prop(L"cpu.utilization_pct", perfValue(s.busyPct), src, L"%"));
    c.properties.push_back(prop(fact::kCpuPerformanceLimitPct, perfValue(s.limitMinPct), src, L"%"));
    c.properties.push_back(prop(fact::kCpuThermalThrottling, raw.perf ? valueOf(s.limited) : Value(Unavailable{raw.perf.error()}), src));
    c.properties.push_back(prop(L"cpu.temperature_c", Unavailable{kNoDriver}, L"Not measured", L"\u00b0C"));
}

void addAcpiZones(const CpuRaw& raw, CpuReport& out) {
    constexpr wchar_t kName[] = L"Motherboard ACPI thermal zone (not the CPU die)";
    if (!raw.acpiZones || raw.acpiZones->empty()) {
        Component c{L"cpu/acpi-zone", Category::Thermal, kName, {}};
        c.properties.push_back(prop(L"acpi.zone_temperature_c",
                                    Unavailable{raw.acpiZones ? L"the firmware exposes no ACPI thermal zone" : raw.acpiZones.error()},
                                    kAcpiWmi, L"\u00b0C"));
        out.components.push_back(std::move(c));
        return;
    }
    std::vector<Evidence> ev;
    for (std::size_t i = 0; i < raw.acpiZones->size(); ++i) {
        const AcpiZone& z = (*raw.acpiZones)[i];
        Component c{L"cpu/acpi-zone/" + std::to_wstring(i), Category::Thermal, std::wstring(kName) + L": " + z.instance, {}};
        Property p = prop(L"acpi.zone_temperature_c", valueOf(acpiZoneCelsius(z.tenthsKelvin)), kAcpiWmi, L"\u00b0C");
        ev.push_back({kAcpiWmi, z.instance + L" = " + formatValue(p.value) + L" (raw " + std::to_wstring(z.tenthsKelvin) + L" tenths of K)"});
        c.properties.push_back(std::move(p));
        out.components.push_back(std::move(c));
    }
    out.findings.push_back(finding(L"cpu.acpi-thermal-zone", Category::Thermal, Status::Info, kName,
                                   L"The firmware reports ACPI thermal zone temperatures",
                                   L"These come from the motherboard firmware (ACPI), not from the processor's own sensor. Many "
                                   L"boards report a fixed or slowly updated value here, so they are shown for reference only and "
                                   L"are not used to judge processor temperature.",
                                   std::move(ev)));
}

void addPowerPlan(const CpuRaw& raw, CpuReport& out) {
    Component c{L"config/power-plan", Category::Configuration, L"Power plan", {}};
    Value guid = raw.powerPlan ? Value(raw.powerPlan->guid) : Value(Unavailable{raw.powerPlan.error()});
    Value name = raw.powerPlan ? valueOf(raw.powerPlan->name) : Value(Unavailable{raw.powerPlan.error()});
    c.properties.push_back(prop(fact::kPowerPlanName, std::move(name), L"PowerReadFriendlyName"));
    c.properties.push_back(prop(fact::kPowerPlanGuid, std::move(guid), kPowerPlanApi));
    c.properties.push_back(prop(fact::kPowerOnAc, valueOf(raw.onAc), kPowerStatusApi));
    out.components.push_back(std::move(c));
}

}  // namespace

std::wstring cacheKey(const CacheGroup& c) {
    std::wstring key = L"cpu.cache_l" + std::to_wstring(c.level);
    if (c.type == CacheType::Data) key += L"d";
    else if (c.type == CacheType::Instruction) key += L"i";
    return key;
}

CpuReport buildCpuReport(const CpuRaw& raw) {
    CpuReport out;
    std::optional<CpuidInfo> id;
    std::wstring cpuidError;
    if (!raw.cpuid) cpuidError = raw.cpuid.error();
    else if (!(id = decodeCpuid(*raw.cpuid))) cpuidError = L"CPUID returned no data";

    // The brand string is the cpu.name property; a short component name keeps the tab readable.
    Component cpu{L"cpu/processor", Category::Processor, L"Processor", {}};
    addIdentity(id, cpuidError, raw, cpu);
    addTopology(raw.topology, cpu);
    addFeatures(id, cpuidError, raw, cpu, out);
    addClocksAndLoad(id, cpuidError, raw, cpu);
    out.components.insert(out.components.begin(), std::move(cpu));

    const std::wstring subject = id && id->brand ? *id->brand : std::wstring(L"Processor");
    out.findings.push_back(finding(L"cpu.temperature", Category::Processor, Status::Unavailable, subject,
                                   L"Processor temperature could not be read",
                                   L"Nothing was guessed. The processor's own temperature sensor can only be read from kernel "
                                   L"mode, which needs a kernel driver; this program never installs or ships one.",
                                   {}, L"Use the motherboard vendor's tool or the BIOS/UEFI hardware monitor to see it."));
    addAcpiZones(raw, out);
    addPowerPlan(raw, out);
    return out;
}

}  // namespace pchc::cpu
