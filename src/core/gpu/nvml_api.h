// The few NVIDIA Management Library (NVML) entry points this tool uses, declared here so
// nothing is linked statically and no NVIDIA SDK header is needed at build time.
//
// Source: "NVML API Reference Guide" (docs.nvidia.com/deploy/nvml-api/), the public C API
// that nvml.dll exports. Only stable, documented functions are used; types and enum values
// are copied from that reference. All of them only read state: no setter is declared.
//
// nvml.dll is loaded at run time (see platform/nvml.h) and the pointers below are filled
// with GetProcAddress; any of them may be null on an old driver, and the reader treats a
// null entry as "this NVML version does not provide it". The struct is plain function
// pointers so tests can pass fake implementations.
#pragma once

#include <cstdint>

namespace pchc::gpu::nvml {

using Return = int;  // nvmlReturn_t
struct DeviceSt;
using Device = DeviceSt*;  // nvmlDevice_t (opaque)

// nvmlReturn_t values.
inline constexpr Return kSuccess = 0;
inline constexpr Return kErrorUninitialized = 1;
inline constexpr Return kErrorInvalidArgument = 2;
inline constexpr Return kErrorNotSupported = 3;
inline constexpr Return kErrorNoPermission = 4;
inline constexpr Return kErrorNotFound = 6;
inline constexpr Return kErrorInsufficientSize = 7;
inline constexpr Return kErrorInsufficientPower = 8;
inline constexpr Return kErrorDriverNotLoaded = 9;
inline constexpr Return kErrorTimeout = 10;
inline constexpr Return kErrorLibraryNotFound = 12;
inline constexpr Return kErrorFunctionNotFound = 13;
inline constexpr Return kErrorCorruptedInforom = 14;
inline constexpr Return kErrorGpuIsLost = 15;
inline constexpr Return kErrorResetRequired = 16;
inline constexpr Return kErrorOperatingSystem = 17;
inline constexpr Return kErrorLibRmVersionMismatch = 18;
inline constexpr Return kErrorNoData = 21;
inline constexpr Return kErrorUnknown = 999;

// nvmlTemperatureSensors_t
inline constexpr int kTemperatureGpu = 0;
// nvmlTemperatureThresholds_t
inline constexpr int kThresholdShutdown = 0;  // GPU shuts down at this temperature.
inline constexpr int kThresholdSlowdown = 1;  // GPU starts hardware slowdown.
inline constexpr int kThresholdMemMax = 2;
inline constexpr int kThresholdGpuMax = 3;    // Maximum GPU operating temperature.
// nvmlClockType_t
inline constexpr int kClockGraphics = 0;
inline constexpr int kClockSm = 1;
inline constexpr int kClockMem = 2;
inline constexpr int kClockVideo = 3;
// nvmlMemoryErrorType_t
inline constexpr int kMemoryErrorCorrected = 0;
inline constexpr int kMemoryErrorUncorrected = 1;
// nvmlEccCounterType_t
inline constexpr int kVolatileEcc = 0;   // Since the last driver load.
inline constexpr int kAggregateEcc = 1;  // Over the lifetime of the GPU.
// nvmlEnableState_t
inline constexpr int kFeatureDisabled = 0;
inline constexpr int kFeatureEnabled = 1;
// nvmlPstates_t: 0 (max performance) .. 15, 32 = unknown.
inline constexpr int kPstateUnknown = 32;

// nvmlClocksEventReasons (formerly nvmlClocksThrottleReasons) bit mask.
inline constexpr std::uint64_t kReasonGpuIdle = 0x1;
inline constexpr std::uint64_t kReasonApplicationsClocksSetting = 0x2;
inline constexpr std::uint64_t kReasonSwPowerCap = 0x4;
inline constexpr std::uint64_t kReasonHwSlowdown = 0x8;
inline constexpr std::uint64_t kReasonSyncBoost = 0x10;
inline constexpr std::uint64_t kReasonSwThermalSlowdown = 0x20;
inline constexpr std::uint64_t kReasonHwThermalSlowdown = 0x40;
inline constexpr std::uint64_t kReasonHwPowerBrakeSlowdown = 0x80;
inline constexpr std::uint64_t kReasonDisplayClockSetting = 0x100;

// Buffer sizes from the reference.
inline constexpr unsigned kDriverVersionBufferSize = 80;  // NVML_SYSTEM_DRIVER_VERSION_BUFFER_SIZE
inline constexpr unsigned kDeviceNameBufferSize = 96;     // NVML_DEVICE_NAME_V2_BUFFER_SIZE

// nvmlPciInfo_t as filled by nvmlDeviceGetPciInfo_v3.
struct PciInfo {
    char busIdLegacy[16];
    unsigned int domain;
    unsigned int bus;
    unsigned int device;
    unsigned int pciDeviceId;     // (device id << 16) | vendor id
    unsigned int pciSubSystemId;  // (subsystem id << 16) | subsystem vendor id
    char busId[32];
};
static_assert(sizeof(PciInfo) == 68, "nvmlPciInfo_t layout");

struct Memory {  // nvmlMemory_t
    unsigned long long total, free, used;
};
struct Utilization {  // nvmlUtilization_t
    unsigned int gpu, memory;
};

struct Functions {
    Return (*init)() = nullptr;      // nvmlInit_v2
    Return (*shutdown)() = nullptr;  // nvmlShutdown
    const char* (*errorString)(Return) = nullptr;
    Return (*systemGetDriverVersion)(char*, unsigned int) = nullptr;
    Return (*deviceGetCount)(unsigned int*) = nullptr;                 // nvmlDeviceGetCount_v2
    Return (*deviceGetHandleByIndex)(unsigned int, Device*) = nullptr;  // nvmlDeviceGetHandleByIndex_v2
    Return (*deviceGetName)(Device, char*, unsigned int) = nullptr;
    Return (*deviceGetPciInfo)(Device, PciInfo*) = nullptr;  // nvmlDeviceGetPciInfo_v3
    Return (*deviceGetTemperature)(Device, int, unsigned int*) = nullptr;
    Return (*deviceGetTemperatureThreshold)(Device, int, unsigned int*) = nullptr;
    Return (*deviceGetFanSpeed)(Device, unsigned int*) = nullptr;
    Return (*deviceGetClockInfo)(Device, int, unsigned int*) = nullptr;
    Return (*deviceGetMaxClockInfo)(Device, int, unsigned int*) = nullptr;
    Return (*deviceGetPowerUsage)(Device, unsigned int*) = nullptr;          // milliwatts
    Return (*deviceGetEnforcedPowerLimit)(Device, unsigned int*) = nullptr;  // milliwatts
    Return (*deviceGetCurrentClocksEventReasons)(Device, unsigned long long*) = nullptr;
    Return (*deviceGetCurrentClocksThrottleReasons)(Device, unsigned long long*) = nullptr;  // older drivers
    Return (*deviceGetCurrPcieLinkWidth)(Device, unsigned int*) = nullptr;
    Return (*deviceGetMaxPcieLinkWidth)(Device, unsigned int*) = nullptr;
    Return (*deviceGetCurrPcieLinkGeneration)(Device, unsigned int*) = nullptr;
    Return (*deviceGetMaxPcieLinkGeneration)(Device, unsigned int*) = nullptr;
    Return (*deviceGetUtilizationRates)(Device, Utilization*) = nullptr;
    Return (*deviceGetMemoryInfo)(Device, Memory*) = nullptr;
    Return (*deviceGetPerformanceState)(Device, int*) = nullptr;
    Return (*deviceGetEccMode)(Device, int*, int*) = nullptr;
    Return (*deviceGetTotalEccErrors)(Device, int, int, unsigned long long*) = nullptr;
};

}  // namespace pchc::gpu::nvml
