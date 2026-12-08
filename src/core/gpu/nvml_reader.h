// Reads one snapshot of every NVIDIA GPU through an NVML function table (real or fake).
// Each value is a Result: a reading, or why it is missing (not supported by this GPU,
// entry point absent in this driver's NVML, NVML error text).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/gpu/nvml_api.h"
#include "core/result.h"

namespace pchc::gpu {

struct NvmlPci {
    std::uint32_t vendorId = 0, deviceId = 0;     // From pciDeviceId.
    std::uint32_t subsystemId = 0;                // pciSubSystemId as is.
    std::uint32_t domain = 0, bus = 0, device = 0;
    std::wstring busId;                           // "00000000:01:00.0"
};

struct NvmlMemoryUse {
    std::uint64_t totalBytes = 0, usedBytes = 0;
};

template <class T>
Result<T> notRead() {
    return Result<T>::fail(L"Not read");
}

struct NvmlDeviceReading {
    unsigned index = 0;
    Result<std::wstring> name = notRead<std::wstring>();
    Result<NvmlPci> pci = notRead<NvmlPci>();
    Result<std::uint32_t> temperatureC = notRead<std::uint32_t>();
    Result<std::uint32_t> slowdownC = notRead<std::uint32_t>();   // Vendor slowdown threshold.
    Result<std::uint32_t> shutdownC = notRead<std::uint32_t>();   // Vendor shutdown threshold.
    Result<std::uint32_t> gpuMaxC = notRead<std::uint32_t>();     // Vendor max operating temperature.
    Result<std::uint32_t> fanPercent = notRead<std::uint32_t>();
    Result<std::uint32_t> graphicsMhz = notRead<std::uint32_t>();
    Result<std::uint32_t> memoryMhz = notRead<std::uint32_t>();
    Result<std::uint32_t> maxGraphicsMhz = notRead<std::uint32_t>();
    Result<std::uint32_t> maxMemoryMhz = notRead<std::uint32_t>();
    Result<std::uint32_t> powerMw = notRead<std::uint32_t>();
    Result<std::uint32_t> powerLimitMw = notRead<std::uint32_t>();
    Result<std::uint64_t> clocksEventReasons = notRead<std::uint64_t>();
    Result<std::uint32_t> pcieWidth = notRead<std::uint32_t>();
    Result<std::uint32_t> pcieMaxWidth = notRead<std::uint32_t>();
    Result<std::uint32_t> pcieGen = notRead<std::uint32_t>();
    Result<std::uint32_t> pcieMaxGen = notRead<std::uint32_t>();
    Result<std::uint32_t> gpuUtilPercent = notRead<std::uint32_t>();
    Result<std::uint32_t> memoryUtilPercent = notRead<std::uint32_t>();
    Result<NvmlMemoryUse> memory = notRead<NvmlMemoryUse>();
    Result<std::uint32_t> pstate = notRead<std::uint32_t>();
    Result<bool> eccEnabled = notRead<bool>();
    Result<std::uint64_t> eccUncorrectedVolatile = notRead<std::uint64_t>();
    Result<std::uint64_t> eccUncorrectedAggregate = notRead<std::uint64_t>();
    Result<std::uint64_t> eccCorrectedVolatile = notRead<std::uint64_t>();
    Result<std::uint64_t> eccCorrectedAggregate = notRead<std::uint64_t>();
};

struct NvmlSnapshot {
    std::optional<std::wstring> error;  // NVML could not start; no devices then.
    Result<std::wstring> driverVersion = notRead<std::wstring>();
    std::vector<NvmlDeviceReading> devices;
};

// Text of an NVML return code. NOT_SUPPORTED gets plain wording since it is common and
// means "this GPU does not report it", not a fault.
std::wstring nvmlErrorText(const nvml::Functions& f, nvml::Return code);

// Calls init, reads every device, calls shutdown. Never throws; a null entry point makes
// only the values that need it unavailable.
NvmlSnapshot readNvml(const nvml::Functions& f);

// Names of the set bits of a clocks event (throttle) reason mask, e.g. "HW thermal slowdown".
std::vector<std::wstring> clocksEventReasonNames(std::uint64_t mask);

}  // namespace pchc::gpu
