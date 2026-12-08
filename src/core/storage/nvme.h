// NVMe data structure parsers (NVM Express Base Specification 2.0). Pure and portable: the
// input is the raw payload Windows returns for a protocol-specific storage query, so these
// are unit-tested on Linux with synthetic buffers. Nothing here guesses: a field the drive
// marks as "not reported" stays nullopt.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include "core/result.h"

namespace pchc::storage {

// A 128-bit little-endian counter as the NVMe health log stores them.
struct U128 {
    std::uint64_t low = 0;
    std::uint64_t high = 0;
    bool fitsInt64() const { return high == 0 && low <= 0x7FFF'FFFF'FFFF'FFFFull; }
    double approx() const { return static_cast<double>(high) * 18446744073709551616.0 + static_cast<double>(low); }
};

// Kelvin as reported by the drive (0 = not reported) -> whole degrees Celsius. The spec
// reports integral kelvins; we subtract 273, as the Windows inbox driver and the NVMe CLI do.
std::optional<int> kelvinToCelsius(std::uint16_t kelvin);

// SMART / Health Information log page (Log Identifier 02h), 512 bytes.
// Offsets: NVMe Base Specification 2.0, Figure 207 ("SMART / Health Information Log Page").
struct NvmeHealthLog {
    static constexpr std::size_t kSize = 512;

    std::uint8_t criticalWarning = 0;          // Byte 0, bit field (see kCriticalWarning*).
    std::uint16_t compositeTemperatureK = 0;   // Bytes 1-2.
    std::uint8_t availableSparePct = 0;        // Byte 3.
    std::uint8_t availableSpareThresholdPct = 0;  // Byte 4.
    std::uint8_t percentageUsed = 0;           // Byte 5; may exceed 100 (up to 255).
    std::uint8_t enduranceGroupWarning = 0;    // Byte 6.
    U128 dataUnitsRead;                        // Bytes 32-47, units of 1000 x 512 bytes.
    U128 dataUnitsWritten;                     // Bytes 48-63.
    U128 hostReadCommands;                     // Bytes 64-79.
    U128 hostWriteCommands;                    // Bytes 80-95.
    U128 controllerBusyMinutes;                // Bytes 96-111.
    U128 powerCycles;                          // Bytes 112-127.
    U128 powerOnHours;                         // Bytes 128-143.
    U128 unsafeShutdowns;                      // Bytes 144-159.
    U128 mediaErrors;                          // Bytes 160-175, media and data integrity errors.
    U128 errorLogEntries;                      // Bytes 176-191, number of error information log entries.
    std::uint32_t warningTempMinutes = 0;      // Bytes 192-195.
    std::uint32_t criticalTempMinutes = 0;     // Bytes 196-199.
    std::array<std::uint16_t, 8> sensorK{};    // Bytes 200-215, 0 = sensor not implemented.
};

// Critical Warning bits (Figure 207, byte 0).
inline constexpr std::uint8_t kCriticalWarningSpare = 1u << 0;        // Available spare below threshold.
inline constexpr std::uint8_t kCriticalWarningTemperature = 1u << 1;  // Temperature over/under threshold.
inline constexpr std::uint8_t kCriticalWarningReliability = 1u << 2;  // NVM subsystem reliability degraded.
inline constexpr std::uint8_t kCriticalWarningReadOnly = 1u << 3;     // Media placed in read-only mode.
inline constexpr std::uint8_t kCriticalWarningBackup = 1u << 4;       // Volatile memory backup failed.
inline constexpr std::uint8_t kCriticalWarningPmr = 1u << 5;          // Persistent memory region read-only.

// Fails (with a reason) when fewer than 512 bytes are given; longer buffers are accepted
// and the extra bytes ignored.
Result<NvmeHealthLog> parseNvmeHealthLog(std::span<const std::uint8_t> bytes);

// "Data Units" are thousands of 512-byte units (spec: value 1 = 512,000 bytes).
inline constexpr double kNvmeDataUnitBytes = 512'000.0;

// Identify Controller data structure (CNS 01h), 4096 bytes. Only the fields we report.
// Offsets: NVMe Base Specification 2.0, Figure 275.
struct NvmeIdentifyController {
    static constexpr std::size_t kSize = 4096;
    static constexpr std::size_t kMinParsed = 270;  // Through CCTEMP.

    std::uint16_t pciVendorId = 0;    // Bytes 0-1.
    std::wstring serialNumber;        // Bytes 4-23, ASCII, space padded (trimmed here).
    std::wstring modelNumber;         // Bytes 24-63.
    std::wstring firmwareRevision;    // Bytes 64-71.
    std::uint16_t warningTempK = 0;   // Bytes 266-267, WCTEMP; 0 = not reported.
    std::uint16_t criticalTempK = 0;  // Bytes 268-269, CCTEMP; 0 = not reported.
};

// Needs at least the first 270 bytes (through CCTEMP); a shorter buffer fails.
Result<NvmeIdentifyController> parseNvmeIdentifyController(std::span<const std::uint8_t> bytes);

// Whether a buffer plausibly is an Identify Controller structure: the serial (4-23) and model
// (24-63) fields are printable ASCII padded with spaces or NULs, and the model is not blank. Some
// drivers answer a device-level CNS 01h query with other Identify data (seen on a real PC: the
// Identify Namespace structure, whose bytes decode to a model of "?"), so the caller checks
// before trusting the strings and the temperature limits.
bool looksLikeIdentifyController(std::span<const std::uint8_t> bytes);

}  // namespace pchc::storage
