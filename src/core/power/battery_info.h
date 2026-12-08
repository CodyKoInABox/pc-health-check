// Turns what the platform layer read about a battery and the power settings into report
// components. Pure: no Windows headers. Anything not read is Unavailable with the reason; a
// computer without a battery is a normal answer ("No battery (desktop)"), not a failure.
#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include "core/model.h"
#include "core/power/battery_data.h"
#include "core/result.h"

namespace pchc::power {

// What was read from one battery. Every field is an independent query that may have failed.
struct BatteryReading {
    std::size_t index = 0;  // 0-based among the batteries found.
    Result<BatteryInformation> information;
    Result<BatteryStatus> status;
    Result<std::wstring> deviceName, manufacturer, serial;
    Result<ManufactureDate> manufactureDate;
};

// "battery/<index>".
std::wstring batteryComponentId(std::size_t index);
inline constexpr std::wstring_view kBatteryIdPrefix = L"battery/";
inline constexpr std::wstring_view kPowerSettingsId = L"power/settings";

Component batteryComponent(const BatteryReading& reading);

// No battery found: info, "No battery (desktop)". `enumerationError` non-empty means the list of
// batteries could not be read at all, so presence is Unavailable instead.
Component noBatteryComponent(const std::wstring& enumerationError);

// Wear in percent from the battery's own design and full-charge capacities; nullopt when either is
// missing or zero. A battery that reports slightly more than its design capacity has zero wear.
std::optional<double> wearPercent(std::uint32_t designMwh, std::uint32_t fullMwh);

// What was read about power management; each part may have failed on its own.
struct PowerSettingsSnapshot {
    Result<std::uint32_t> cpuMinAcPct, cpuMaxAcPct, cpuMinDcPct, cpuMaxDcPct;  // Active plan, processor state.
    Result<bool> fastStartup;       // HiberbootEnabled
    Result<bool> hibernateFilePresent;
    Result<bool> sleepS1, sleepS2, sleepS3, sleepS4;  // Supported by the firmware and the OS.
    Result<bool> modernStandby;  // S0 low power idle (connected standby).
};

Component powerSettingsComponent(const PowerSettingsSnapshot& s);

}  // namespace pchc::power
