#include "platform/nvml.h"

#include <type_traits>

#include "platform/dll.h"

namespace pchc::platform {
namespace {

// Export names from the public NVML API reference (docs.nvidia.com/deploy/nvml-api); the
// versioned names (_v2, _v3) are the ones nvml.h maps the plain names to.
gpu::nvml::Functions bind(const DynamicLibrary& lib) {
    gpu::nvml::Functions f;
    auto get = [&](auto& slot, const char* name) { slot = lib.proc<std::remove_reference_t<decltype(slot)>>(name); };
    get(f.init, "nvmlInit_v2");
    get(f.shutdown, "nvmlShutdown");
    get(f.errorString, "nvmlErrorString");
    get(f.systemGetDriverVersion, "nvmlSystemGetDriverVersion");
    get(f.deviceGetCount, "nvmlDeviceGetCount_v2");
    get(f.deviceGetHandleByIndex, "nvmlDeviceGetHandleByIndex_v2");
    get(f.deviceGetName, "nvmlDeviceGetName");
    get(f.deviceGetPciInfo, "nvmlDeviceGetPciInfo_v3");
    get(f.deviceGetTemperature, "nvmlDeviceGetTemperature");
    get(f.deviceGetTemperatureThreshold, "nvmlDeviceGetTemperatureThreshold");
    get(f.deviceGetFanSpeed, "nvmlDeviceGetFanSpeed");
    get(f.deviceGetClockInfo, "nvmlDeviceGetClockInfo");
    get(f.deviceGetMaxClockInfo, "nvmlDeviceGetMaxClockInfo");
    get(f.deviceGetPowerUsage, "nvmlDeviceGetPowerUsage");
    get(f.deviceGetEnforcedPowerLimit, "nvmlDeviceGetEnforcedPowerLimit");
    get(f.deviceGetCurrentClocksEventReasons, "nvmlDeviceGetCurrentClocksEventReasons");
    get(f.deviceGetCurrentClocksThrottleReasons, "nvmlDeviceGetCurrentClocksThrottleReasons");
    get(f.deviceGetCurrPcieLinkWidth, "nvmlDeviceGetCurrPcieLinkWidth");
    get(f.deviceGetMaxPcieLinkWidth, "nvmlDeviceGetMaxPcieLinkWidth");
    get(f.deviceGetCurrPcieLinkGeneration, "nvmlDeviceGetCurrPcieLinkGeneration");
    get(f.deviceGetMaxPcieLinkGeneration, "nvmlDeviceGetMaxPcieLinkGeneration");
    get(f.deviceGetUtilizationRates, "nvmlDeviceGetUtilizationRates");
    get(f.deviceGetMemoryInfo, "nvmlDeviceGetMemoryInfo");
    get(f.deviceGetPerformanceState, "nvmlDeviceGetPerformanceState");
    get(f.deviceGetEccMode, "nvmlDeviceGetEccMode");
    get(f.deviceGetTotalEccErrors, "nvmlDeviceGetTotalEccErrors");
    return f;
}

}  // namespace

Result<gpu::NvmlSnapshot> readNvidiaGpus() {
    auto lib = DynamicLibrary::loadSystem(L"nvml.dll");
    if (!lib) {
        auto legacy = DynamicLibrary::loadFromProgramFiles(L"NVIDIA Corporation\\NVSMI\\nvml.dll");
        if (!legacy)
            return Result<gpu::NvmlSnapshot>::fail(L"NVIDIA's monitoring library (nvml.dll, installed with the "
                                                   L"driver) was not found. " +
                                                   lib.error() + L"; " + legacy.error());
        lib = std::move(legacy);
    }
    return gpu::readNvml(bind(*lib));
}

}  // namespace pchc::platform
