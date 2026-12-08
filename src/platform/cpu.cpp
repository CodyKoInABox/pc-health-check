#include "platform/cpu.h"

#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <powrprof.h>

#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <cpuid.h>
#endif

#include <algorithm>
#include <cstddef>
#include <cwchar>

#include "core/text.h"
#include "platform/registry.h"
#include "platform/win_error.h"
#include "platform/wmi.h"

namespace pchc::platform {
namespace {

namespace lpi = cpu::lpi;

// The pure parser reads the buffer by documented offsets; pin them against the SDK headers.
// (Only fields every supported header version declares: older MinGW headers still call
// EfficiencyClass "Reserved[0]" and lack CACHE_RELATIONSHIP.GroupCount.)
static_assert(offsetof(SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX, Processor) == lpi::kHeaderSize);
static_assert(lpi::kHeaderSize + offsetof(PROCESSOR_RELATIONSHIP, Flags) == lpi::kProcessorFlags);
static_assert(lpi::kHeaderSize + offsetof(PROCESSOR_RELATIONSHIP, GroupCount) == lpi::kProcessorGroupCount);
static_assert(lpi::kHeaderSize + offsetof(PROCESSOR_RELATIONSHIP, GroupMask) == lpi::kProcessorGroupMask);
static_assert(lpi::kHeaderSize + offsetof(CACHE_RELATIONSHIP, Level) == lpi::kCacheLevel);
static_assert(lpi::kHeaderSize + offsetof(CACHE_RELATIONSHIP, Associativity) == lpi::kCacheAssociativity);
static_assert(lpi::kHeaderSize + offsetof(CACHE_RELATIONSHIP, LineSize) == lpi::kCacheLineSize);
static_assert(lpi::kHeaderSize + offsetof(CACHE_RELATIONSHIP, CacheSize) == lpi::kCacheSize);
static_assert(lpi::kHeaderSize + offsetof(CACHE_RELATIONSHIP, Type) == lpi::kCacheType);
static_assert(sizeof(GROUP_AFFINITY) == lpi::kGroupAffinitySize);
static_assert(RelationProcessorCore == lpi::kRelationProcessorCore && RelationCache == lpi::kRelationCache &&
              RelationProcessorPackage == lpi::kRelationProcessorPackage && RelationNumaNode == lpi::kRelationNumaNode);

cpu::CpuidRegs cpuid(std::uint32_t leaf, std::uint32_t subleaf) {
    cpu::CpuidRegs r;
#if defined(_MSC_VER)
    int v[4];
    __cpuidex(v, static_cast<int>(leaf), static_cast<int>(subleaf));
    r = {static_cast<std::uint32_t>(v[0]), static_cast<std::uint32_t>(v[1]), static_cast<std::uint32_t>(v[2]),
         static_cast<std::uint32_t>(v[3])};
#else
    unsigned a, b, c, d;
    __cpuid_count(leaf, subleaf, a, b, c, d);
    r = {a, b, c, d};
#endif
    return r;
}

cpu::CpuidDump readCpuid() {
    cpu::CpuidDump d;
    const std::uint32_t maxBasic = cpuid(0, 0).eax;
    const std::uint32_t maxExtended = cpuid(0x80000000u, 0).eax;
    for (std::uint32_t leaf : cpu::leavesToRead(maxBasic, maxExtended)) d.entries.push_back({leaf, 0, cpuid(leaf, 0)});
    if (const cpu::CpuidRegs* l1 = d.find(1); l1 && (l1->ecx & (1u << 31)))  // Hypervisor present.
        d.entries.push_back({0x40000000u, 0, cpuid(0x40000000u, 0)});
    return d;
}

Result<std::vector<std::uint8_t>> microcodeBytes() {
    const auto key = RegKey::open(RegHive::LocalMachine, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0");
    if (!key) return Result<std::vector<std::uint8_t>>::fail(key.error());
    auto raw = key->readRaw(L"Update Revision");
    if (!raw) return Result<std::vector<std::uint8_t>>::fail(raw.error());
    if (raw->type != REG_BINARY) return Result<std::vector<std::uint8_t>>::fail(L"the value is not REG_BINARY");
    return std::move(raw->data);
}

// PROCESSOR_POWER_INFORMATION is documented but declared in no SDK header.
struct ProcessorPowerInformation {
    ULONG number, maxMhz, currentMhz, mhzLimit, maxIdleState, currentIdleState;
};

Result<std::uint32_t> powerInfoMaxMHz() {
    const DWORD count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (count == 0) return Result<std::uint32_t>::fail(L"GetActiveProcessorCount: " + win32ErrorMessage(GetLastError()));
    std::vector<ProcessorPowerInformation> info(count);
    const LONG status = CallNtPowerInformation(ProcessorInformation, nullptr, 0, info.data(),
                                               static_cast<ULONG>(info.size() * sizeof(ProcessorPowerInformation)));
    if (status != 0) return Result<std::uint32_t>::fail(L"CallNtPowerInformation failed (NTSTATUS " + hex(static_cast<std::uint32_t>(status), 8) + L")");
    ULONG best = 0;
    for (const auto& p : info) best = std::max(best, p.maxMhz);
    return static_cast<std::uint32_t>(best);
}

std::wstring pdhError(PDH_STATUS s) {
    switch (s) {
        case static_cast<PDH_STATUS>(PDH_CSTATUS_NO_OBJECT): return L"the Processor Information counter set is not available";
        case static_cast<PDH_STATUS>(PDH_CSTATUS_NO_COUNTER): return L"this Windows version does not provide the counter";
        case static_cast<PDH_STATUS>(PDH_INVALID_DATA): return L"the counter returned no valid data";
        case static_cast<PDH_STATUS>(PDH_CALC_NEGATIVE_DENOMINATOR):
        case static_cast<PDH_STATUS>(PDH_CALC_NEGATIVE_VALUE): return L"the counter could not compute a value";
        case static_cast<PDH_STATUS>(PDH_NO_DATA): return L"the counter returned no data";
        default: return L"performance counter error " + hex(static_cast<std::uint32_t>(s), 8);
    }
}

class PdhQuery {
public:
    PdhQuery() = default;
    ~PdhQuery() {
        if (query_) PdhCloseQuery(query_);
    }
    PdhQuery(const PdhQuery&) = delete;
    PdhQuery& operator=(const PdhQuery&) = delete;

    PDH_STATUS open() { return PdhOpenQueryW(nullptr, 0, &query_); }
    Result<PDH_HCOUNTER> add(const wchar_t* path) {
        PDH_HCOUNTER c = nullptr;
        const PDH_STATUS s = PdhAddEnglishCounterW(query_, path, 0, &c);
        if (s != ERROR_SUCCESS) return Result<PDH_HCOUNTER>::fail(pdhError(s));
        return c;
    }
    PDH_STATUS collect() { return PdhCollectQueryData(query_); }

private:
    PDH_HQUERY query_ = nullptr;
};

Result<double> read(const Result<PDH_HCOUNTER>& counter) {
    if (!counter) return Result<double>::fail(counter.error());
    PDH_FMT_COUNTERVALUE v{};
    const PDH_STATUS s = PdhGetFormattedCounterValue(*counter, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v);
    if (s != ERROR_SUCCESS) return Result<double>::fail(pdhError(s));
    if (v.CStatus != PDH_CSTATUS_VALID_DATA && v.CStatus != PDH_CSTATUS_NEW_DATA) return Result<double>::fail(pdhError(static_cast<PDH_STATUS>(v.CStatus)));
    return v.doubleValue;
}

// Sleeps in short slices so a cancel is noticed quickly.
bool waitOrCancel(unsigned ms, const std::function<bool()>& cancelled) {
    for (unsigned waited = 0; waited < ms; waited += 50) {
        if (cancelled && cancelled()) return false;
        Sleep(std::min(50u, ms - waited));
    }
    return !(cancelled && cancelled());
}

Result<std::vector<cpu::PerfSample>> samplePerf(const CpuSampling& sampling, const std::function<bool()>& cancelled) {
    PdhQuery q;
    if (const PDH_STATUS s = q.open(); s != ERROR_SUCCESS) return Result<std::vector<cpu::PerfSample>>::fail(L"PdhOpenQuery: " + pdhError(s));
    const auto perf = q.add(L"\\Processor Information(_Total)\\% Processor Performance");
    const auto limit = q.add(L"\\Processor Information(_Total)\\% Performance Limit");
    const auto freq = q.add(L"\\Processor Information(_Total)\\Processor Frequency");
    const auto busy = q.add(L"\\Processor Information(_Total)\\% Processor Time");
    if (!perf && !limit && !freq && !busy) return Result<std::vector<cpu::PerfSample>>::fail(perf.error());
    // Rate counters need a first collection as the baseline.
    if (const PDH_STATUS s = q.collect(); s != ERROR_SUCCESS) return Result<std::vector<cpu::PerfSample>>::fail(L"PdhCollectQueryData: " + pdhError(s));
    std::vector<cpu::PerfSample> out;
    for (unsigned i = 0; i < sampling.samples; ++i) {
        if (!waitOrCancel(sampling.intervalMs, cancelled)) break;
        if (const PDH_STATUS s = q.collect(); s != ERROR_SUCCESS) {
            const Result<double> fail = Result<double>::fail(pdhError(s));
            out.push_back({fail, fail, fail, fail});
            continue;
        }
        out.push_back({read(perf), read(limit), read(freq), read(busy)});
    }
    if (out.empty()) return Result<std::vector<cpu::PerfSample>>::fail(L"cancelled before the first sample");
    return out;
}

Result<bool> virtualizationFirmwareEnabled() {
    constexpr DWORD kPfVirtFirmwareEnabled = 21;  // PF_VIRT_FIRMWARE_ENABLED (Windows 8+)
    return IsProcessorFeaturePresent(kPfVirtFirmwareEnabled) != FALSE;
}

Result<std::vector<cpu::AcpiZone>> acpiZones() {
    auto wmi = WmiConnection::connect(L"ROOT\\WMI");
    if (!wmi) return Result<std::vector<cpu::AcpiZone>>::fail(wmi.error());
    WmiQueryOptions options;
    options.maxRows = 64;
    options.timeoutMs = 5000;
    auto rows = wmi->query(L"SELECT InstanceName, CurrentTemperature FROM MSAcpi_ThermalZoneTemperature", options);
    if (!rows) return Result<std::vector<cpu::AcpiZone>>::fail(rows.error());
    std::vector<cpu::AcpiZone> zones;
    for (const WmiRow& row : rows->rows) {
        const Value* name = row.find(L"InstanceName");
        const Value* temp = row.find(L"CurrentTemperature");
        const auto* t = temp ? std::get_if<std::int64_t>(temp) : nullptr;
        if (!t) continue;
        const auto* n = name ? std::get_if<std::wstring>(name) : nullptr;
        zones.push_back({n ? *n : L"zone " + std::to_wstring(zones.size()), *t});
    }
    return zones;
}

std::wstring guidText(const GUID& g) {
    wchar_t buf[40];
    std::swprintf(buf, 40, L"%08lx-%04hx-%04hx-%02x%02x-%02x%02x%02x%02x%02x%02x", static_cast<unsigned long>(g.Data1), g.Data2, g.Data3,
                  g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return buf;
}

Result<cpu::PowerPlan> activePowerPlan() {
    GUID* scheme = nullptr;
    if (const DWORD rc = PowerGetActiveScheme(nullptr, &scheme); rc != ERROR_SUCCESS || !scheme)
        return Result<cpu::PowerPlan>::fail(L"PowerGetActiveScheme: " + win32ErrorMessage(rc));
    cpu::PowerPlan plan;
    plan.guid = guidText(*scheme);
    DWORD bytes = 0;
    DWORD rc = PowerReadFriendlyName(nullptr, scheme, nullptr, nullptr, nullptr, &bytes);
    if (rc == ERROR_SUCCESS && bytes >= sizeof(wchar_t)) {
        std::wstring name(bytes / sizeof(wchar_t), L'\0');
        rc = PowerReadFriendlyName(nullptr, scheme, nullptr, nullptr, reinterpret_cast<UCHAR*>(name.data()), &bytes);
        if (rc == ERROR_SUCCESS) {
            name.resize(std::wcslen(name.c_str()));
            plan.name = std::move(name);
        }
    }
    if (rc != ERROR_SUCCESS) plan.name = Result<std::wstring>::fail(L"PowerReadFriendlyName: " + win32ErrorMessage(rc));
    else if (!plan.name) plan.name = Result<std::wstring>::fail(L"the plan has no name");
    LocalFree(scheme);
    return plan;
}

Result<bool> onAcPower() {
    SYSTEM_POWER_STATUS s{};
    if (!GetSystemPowerStatus(&s)) return Result<bool>::fail(L"GetSystemPowerStatus: " + win32ErrorMessage(GetLastError()));
    if (s.ACLineStatus == 255) return Result<bool>::fail(L"Windows reports the power source as unknown");
    return s.ACLineStatus == 1;
}

}  // namespace

Result<std::vector<std::uint8_t>> logicalProcessorInformation() {
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || length == 0)
        return Result<std::vector<std::uint8_t>>::fail(L"GetLogicalProcessorInformationEx: " + win32ErrorMessage(GetLastError()));
    std::vector<std::uint8_t> buffer(length);
    if (!GetLogicalProcessorInformationEx(RelationAll, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length))
        return Result<std::vector<std::uint8_t>>::fail(L"GetLogicalProcessorInformationEx: " + win32ErrorMessage(GetLastError()));
    buffer.resize(length);
    return buffer;
}

Result<cpu::Topology> processorTopology() {
    const auto buffer = logicalProcessorInformation();
    if (!buffer) return Result<cpu::Topology>::fail(buffer.error());
    return cpu::parseTopology(*buffer, sizeof(KAFFINITY));
}

cpu::CpuRaw gatherCpuRaw(const CpuSampling& sampling, const std::function<bool()>& cancelled) {
    cpu::CpuRaw raw;
    raw.cpuid = readCpuid();
    raw.topology = processorTopology();
    raw.microcode = microcodeBytes();
    raw.powerInfoMaxMHz = powerInfoMaxMHz();
    raw.virtualizationFirmwareEnabled = virtualizationFirmwareEnabled();
    raw.powerPlan = activePowerPlan();
    raw.onAc = onAcPower();
    raw.acpiZones = acpiZones();
    raw.perfIntervalMs = sampling.intervalMs;
    raw.perf = samplePerf(sampling, cancelled);
    return raw;
}

}  // namespace pchc::platform
