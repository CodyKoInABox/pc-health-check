// Builds the processor components and findings from what the platform layer read.
//
// Pure: Windows is only touched in platform/cpu.cpp. Every value is either measured or an
// Unavailable with its reason; in particular the die temperature is always Unavailable,
// because reading it needs a kernel driver this program does not ship.
//
// Components:
//   cpu/processor         Processor      identity, topology, caches, features, clocks, load
//   cpu/acpi-zone/<n>     Thermal        motherboard ACPI thermal zones (explicitly not the die)
//   config/power-plan     Configuration  the active power plan (rule config.power-plan)
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/cpu/cpuid.h"
#include "core/cpu/signals.h"
#include "core/cpu/topology.h"
#include "core/model.h"
#include "core/result.h"

namespace pchc::cpu {

struct AcpiZone {
    std::wstring instance;     // WMI InstanceName, e.g. "ACPI\ThermalZone\TZ00_0"
    std::int64_t tenthsKelvin = 0;
};

struct PowerPlan {
    std::wstring guid;  // Lower case, no braces.
    Result<std::wstring> name;
};

struct CpuRaw {
    Result<CpuidDump> cpuid;
    Result<Topology> topology;
    Result<std::vector<std::uint8_t>> microcode;  // "Update Revision" REG_BINARY
    Result<std::uint32_t> powerInfoMaxMHz;         // CallNtPowerInformation(ProcessorInformation) MaxMhz
    Result<std::vector<PerfSample>> perf;          // Opening the counter query can fail as a whole.
    unsigned perfIntervalMs = 0;
    Result<bool> virtualizationFirmwareEnabled;    // IsProcessorFeaturePresent(PF_VIRT_FIRMWARE_ENABLED)
    Result<std::vector<AcpiZone>> acpiZones;
    Result<PowerPlan> powerPlan;
    Result<bool> onAc;  // GetSystemPowerStatus ACLineStatus; unknown (255) is a failure.
};

struct CpuReport {
    std::vector<Component> components;
    std::vector<Finding> findings;
};

CpuReport buildCpuReport(const CpuRaw& raw);

// Property key for a cache group: "cpu.cache_l1d", "cpu.cache_l1i", "cpu.cache_l2", "cpu.cache_l3".
std::wstring cacheKey(const CacheGroup& c);

inline constexpr std::wstring_view kCpuIdPrefix = L"cpu/";

}  // namespace pchc::cpu
