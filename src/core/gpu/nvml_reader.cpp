#include "core/gpu/nvml_reader.h"

#include <cstring>

#include "core/text.h"

namespace pchc::gpu {
namespace {

using nvml::Return;

std::wstring fromC(const char* s, std::size_t max) {
    std::size_t n = 0;
    while (n < max && s[n] != '\0') ++n;
    return utf8ToWide(std::string_view(s, n));
}

template <class T>
Result<T> missingEntry(const char* name) {
    return Result<T>::fail(L"This driver's NVML has no " + utf8ToWide(name));
}

// Calls `fn(device, args..., &out)` and turns the return code into a Result.
template <class T, class Fn, class... Args>
Result<T> query(const nvml::Functions& f, Fn fn, const char* name, nvml::Device d, Args... args) {
    if (!fn) return missingEntry<T>(name);
    T value{};
    const Return r = fn(d, args..., &value);
    if (r != nvml::kSuccess) return Result<T>::fail(nvmlErrorText(f, r));
    return value;
}

Result<std::uint32_t> u32(const nvml::Functions& f, Return (*fn)(nvml::Device, unsigned int*), const char* name,
                          nvml::Device d) {
    auto r = query<unsigned int>(f, fn, name, d);
    if (!r) return Result<std::uint32_t>::fail(r.error());
    return static_cast<std::uint32_t>(*r);
}

Result<std::uint32_t> u32(const nvml::Functions& f, Return (*fn)(nvml::Device, int, unsigned int*), const char* name,
                          nvml::Device d, int arg) {
    auto r = query<unsigned int>(f, fn, name, d, arg);
    if (!r) return Result<std::uint32_t>::fail(r.error());
    return static_cast<std::uint32_t>(*r);
}

Result<std::uint64_t> ecc(const nvml::Functions& f, nvml::Device d, int type, int counter) {
    auto r = query<unsigned long long>(f, f.deviceGetTotalEccErrors, "nvmlDeviceGetTotalEccErrors", d, type, counter);
    if (!r) return Result<std::uint64_t>::fail(r.error());
    return static_cast<std::uint64_t>(*r);
}

NvmlDeviceReading readDevice(const nvml::Functions& f, unsigned index, nvml::Device d) {
    NvmlDeviceReading g;
    g.index = index;
    if (!f.deviceGetName) {
        g.name = missingEntry<std::wstring>("nvmlDeviceGetName");
    } else {
        char buf[nvml::kDeviceNameBufferSize] = {};
        const Return r = f.deviceGetName(d, buf, sizeof buf);
        g.name = r == nvml::kSuccess ? Result<std::wstring>(fromC(buf, sizeof buf))
                                     : Result<std::wstring>::fail(nvmlErrorText(f, r));
    }
    if (auto p = query<nvml::PciInfo>(f, f.deviceGetPciInfo, "nvmlDeviceGetPciInfo_v3", d)) {
        NvmlPci pci;
        pci.vendorId = p->pciDeviceId & 0xFFFFu;
        pci.deviceId = p->pciDeviceId >> 16;
        pci.subsystemId = p->pciSubSystemId;
        pci.domain = p->domain;
        pci.bus = p->bus;
        pci.device = p->device;
        pci.busId = fromC(p->busId, sizeof p->busId);
        g.pci = pci;
    } else {
        g.pci = Result<NvmlPci>::fail(p.error());
    }

    g.temperatureC = u32(f, f.deviceGetTemperature, "nvmlDeviceGetTemperature", d, nvml::kTemperatureGpu);
    g.slowdownC = u32(f, f.deviceGetTemperatureThreshold, "nvmlDeviceGetTemperatureThreshold", d, nvml::kThresholdSlowdown);
    g.shutdownC = u32(f, f.deviceGetTemperatureThreshold, "nvmlDeviceGetTemperatureThreshold", d, nvml::kThresholdShutdown);
    g.gpuMaxC = u32(f, f.deviceGetTemperatureThreshold, "nvmlDeviceGetTemperatureThreshold", d, nvml::kThresholdGpuMax);
    g.fanPercent = u32(f, f.deviceGetFanSpeed, "nvmlDeviceGetFanSpeed", d);
    g.graphicsMhz = u32(f, f.deviceGetClockInfo, "nvmlDeviceGetClockInfo", d, nvml::kClockGraphics);
    g.memoryMhz = u32(f, f.deviceGetClockInfo, "nvmlDeviceGetClockInfo", d, nvml::kClockMem);
    g.maxGraphicsMhz = u32(f, f.deviceGetMaxClockInfo, "nvmlDeviceGetMaxClockInfo", d, nvml::kClockGraphics);
    g.maxMemoryMhz = u32(f, f.deviceGetMaxClockInfo, "nvmlDeviceGetMaxClockInfo", d, nvml::kClockMem);
    g.powerMw = u32(f, f.deviceGetPowerUsage, "nvmlDeviceGetPowerUsage", d);
    g.powerLimitMw = u32(f, f.deviceGetEnforcedPowerLimit, "nvmlDeviceGetEnforcedPowerLimit", d);

    // The newer name first; drivers before r535 only export the "throttle" spelling.
    auto reasons = f.deviceGetCurrentClocksEventReasons
                       ? query<unsigned long long>(f, f.deviceGetCurrentClocksEventReasons,
                                                   "nvmlDeviceGetCurrentClocksEventReasons", d)
                       : query<unsigned long long>(f, f.deviceGetCurrentClocksThrottleReasons,
                                                   "nvmlDeviceGetCurrentClocksEventReasons", d);
    g.clocksEventReasons = reasons ? Result<std::uint64_t>(static_cast<std::uint64_t>(*reasons))
                                   : Result<std::uint64_t>::fail(reasons.error());

    g.pcieWidth = u32(f, f.deviceGetCurrPcieLinkWidth, "nvmlDeviceGetCurrPcieLinkWidth", d);
    g.pcieMaxWidth = u32(f, f.deviceGetMaxPcieLinkWidth, "nvmlDeviceGetMaxPcieLinkWidth", d);
    g.pcieGen = u32(f, f.deviceGetCurrPcieLinkGeneration, "nvmlDeviceGetCurrPcieLinkGeneration", d);
    g.pcieMaxGen = u32(f, f.deviceGetMaxPcieLinkGeneration, "nvmlDeviceGetMaxPcieLinkGeneration", d);

    if (auto u = query<nvml::Utilization>(f, f.deviceGetUtilizationRates, "nvmlDeviceGetUtilizationRates", d)) {
        g.gpuUtilPercent = u->gpu;
        g.memoryUtilPercent = u->memory;
    } else {
        g.gpuUtilPercent = Result<std::uint32_t>::fail(u.error());
        g.memoryUtilPercent = Result<std::uint32_t>::fail(u.error());
    }
    if (auto m = query<nvml::Memory>(f, f.deviceGetMemoryInfo, "nvmlDeviceGetMemoryInfo", d))
        g.memory = NvmlMemoryUse{m->total, m->used};
    else
        g.memory = Result<NvmlMemoryUse>::fail(m.error());
    if (auto ps = query<int>(f, f.deviceGetPerformanceState, "nvmlDeviceGetPerformanceState", d)) {
        g.pstate = *ps >= 0 && *ps < nvml::kPstateUnknown ? Result<std::uint32_t>(static_cast<std::uint32_t>(*ps))
                                                          : Result<std::uint32_t>::fail(L"The driver reports an unknown performance state");
    } else {
        g.pstate = Result<std::uint32_t>::fail(ps.error());
    }

    if (!f.deviceGetEccMode) {
        g.eccEnabled = missingEntry<bool>("nvmlDeviceGetEccMode");
    } else {
        int current = 0, pending = 0;
        const Return r = f.deviceGetEccMode(d, &current, &pending);
        g.eccEnabled = r == nvml::kSuccess ? Result<bool>(current == nvml::kFeatureEnabled)
                                           : Result<bool>::fail(nvmlErrorText(f, r));
    }
    if (g.eccEnabled.ok() && *g.eccEnabled) {
        g.eccUncorrectedVolatile = ecc(f, d, nvml::kMemoryErrorUncorrected, nvml::kVolatileEcc);
        g.eccUncorrectedAggregate = ecc(f, d, nvml::kMemoryErrorUncorrected, nvml::kAggregateEcc);
        g.eccCorrectedVolatile = ecc(f, d, nvml::kMemoryErrorCorrected, nvml::kVolatileEcc);
        g.eccCorrectedAggregate = ecc(f, d, nvml::kMemoryErrorCorrected, nvml::kAggregateEcc);
    }
    return g;
}

}  // namespace

std::wstring nvmlErrorText(const nvml::Functions& f, nvml::Return code) {
    switch (code) {
        case nvml::kErrorNotSupported: return L"Not supported by this GPU or driver (NVML)";
        case nvml::kErrorNoPermission: return L"NVML refused access (permission denied)";
        case nvml::kErrorGpuIsLost: return L"NVML lost contact with the GPU (it stopped responding)";
        case nvml::kErrorDriverNotLoaded: return L"The NVIDIA driver is not running";
        default: break;
    }
    std::wstring text = L"NVML error " + std::to_wstring(code);
    if (f.errorString)
        if (const char* s = f.errorString(code); s && *s) text += L": " + fromC(s, 256);
    return text;
}

NvmlSnapshot readNvml(const nvml::Functions& f) {
    NvmlSnapshot snap;
    if (!f.init) {
        snap.error = L"nvml.dll has no nvmlInit_v2 (driver too old)";
        return snap;
    }
    if (const Return r = f.init(); r != nvml::kSuccess) {
        snap.error = L"NVML could not start: " + nvmlErrorText(f, r);
        return snap;
    }
    if (f.systemGetDriverVersion) {
        char buf[nvml::kDriverVersionBufferSize] = {};
        const Return r = f.systemGetDriverVersion(buf, sizeof buf);
        snap.driverVersion = r == nvml::kSuccess ? Result<std::wstring>(fromC(buf, sizeof buf))
                                                 : Result<std::wstring>::fail(nvmlErrorText(f, r));
    } else {
        snap.driverVersion = missingEntry<std::wstring>("nvmlSystemGetDriverVersion");
    }
    unsigned count = 0;
    if (!f.deviceGetCount || !f.deviceGetHandleByIndex) {
        snap.error = L"nvml.dll has no device enumeration (nvmlDeviceGetCount_v2)";
    } else if (const Return r = f.deviceGetCount(&count); r != nvml::kSuccess) {
        snap.error = L"NVML could not count the GPUs: " + nvmlErrorText(f, r);
    } else {
        constexpr unsigned kMaxDevices = 64;
        for (unsigned i = 0; i < count && i < kMaxDevices; ++i) {
            nvml::Device d = nullptr;
            if (f.deviceGetHandleByIndex(i, &d) != nvml::kSuccess || !d) continue;  // e.g. no permission on one GPU
            snap.devices.push_back(readDevice(f, i, d));
        }
    }
    if (f.shutdown) f.shutdown();
    return snap;
}

std::vector<std::wstring> clocksEventReasonNames(std::uint64_t mask) {
    struct Bit {
        std::uint64_t bit;
        const wchar_t* name;
    };
    static constexpr Bit kBits[] = {
        {nvml::kReasonGpuIdle, L"GPU idle"},
        {nvml::kReasonApplicationsClocksSetting, L"application clock setting"},
        {nvml::kReasonSwPowerCap, L"power limit"},
        {nvml::kReasonHwSlowdown, L"hardware slowdown"},
        {nvml::kReasonSyncBoost, L"sync boost"},
        {nvml::kReasonSwThermalSlowdown, L"software thermal slowdown"},
        {nvml::kReasonHwThermalSlowdown, L"hardware thermal slowdown"},
        {nvml::kReasonHwPowerBrakeSlowdown, L"power brake (external power supply signal)"},
        {nvml::kReasonDisplayClockSetting, L"display clock setting"},
    };
    std::vector<std::wstring> out;
    std::uint64_t known = 0;
    for (const Bit& b : kBits) {
        known |= b.bit;
        if (mask & b.bit) out.emplace_back(b.name);
    }
    if (mask & ~known) out.push_back(L"other (" + hex(mask & ~known) + L")");
    return out;
}

}  // namespace pchc::gpu
