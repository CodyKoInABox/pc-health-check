// Parsers for the answers of the battery class driver's query IOCTLs (IOCTL_BATTERY_QUERY_INFORMATION
// and IOCTL_BATTERY_QUERY_STATUS, documented with batclass.h in the Windows Driver Kit). Pure and
// bounds-checked: the platform layer copies the raw reply bytes here, so truncated or nonsense
// replies can be tested without a battery.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "core/result.h"

namespace pchc::power {

// BATTERY_INFORMATION.Capabilities
inline constexpr std::uint32_t kBatterySystemBattery = 0x80000000u;
inline constexpr std::uint32_t kBatteryCapacityRelative = 0x40000000u;

// BATTERY_STATUS.PowerState
inline constexpr std::uint32_t kPowerOnLine = 0x00000001u;
inline constexpr std::uint32_t kPowerDischarging = 0x00000002u;
inline constexpr std::uint32_t kPowerCharging = 0x00000004u;
inline constexpr std::uint32_t kPowerCritical = 0x00000008u;

// BATTERY_INFORMATION (36 bytes).
struct BatteryInformation {
    std::uint32_t capabilities = 0;
    bool rechargeable = false;  // Technology: 1 = rechargeable.
    std::wstring chemistry;     // "Lithium-ion", "NiMH"..., or the raw four characters; empty if blank.
    std::uint32_t designedCapacity = 0;   // mWh, or relative units when kBatteryCapacityRelative is set.
    std::uint32_t fullChargedCapacity = 0;
    std::uint32_t cycleCount = 0;         // 0 when the battery does not report it.
    bool relativeCapacity() const { return (capabilities & kBatteryCapacityRelative) != 0; }
};

// BATTERY_STATUS (16 bytes). Unknown sentinels are turned into nullopt.
struct BatteryStatus {
    std::uint32_t powerState = 0;
    std::optional<std::uint32_t> capacityMwh;  // Remaining charge.
    std::optional<std::uint32_t> voltageMv;
    std::optional<std::int32_t> rateMw;        // Positive while charging, negative while discharging.
};

struct ManufactureDate {
    int year = 0, month = 0, day = 0;
};

Result<BatteryInformation> parseBatteryInformation(std::span<const std::uint8_t> reply);
Result<BatteryStatus> parseBatteryStatus(std::span<const std::uint8_t> reply);
// BATTERY_MANUFACTURE_DATE: day, month, year. Implausible dates (year outside 1995-2100, month 0
// or above 12, day 0 or above 31) fail: some firmware reports zeros.
Result<ManufactureDate> parseManufactureDate(std::span<const std::uint8_t> reply);
// Device name, manufacturer and serial number replies are UTF-16LE text, usually NUL terminated.
Result<std::wstring> parseBatteryText(std::span<const std::uint8_t> reply);

std::wstring chemistryName(const char (&code)[4]);

}  // namespace pchc::power
