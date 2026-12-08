// Pure interpretation of the CPU's run-time signals: performance-counter samples, the
// microcode revision the registry records, and ACPI thermal zone readings.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/result.h"

namespace pchc::cpu {

// One reading of the "Processor Information(_Total)" performance counters (English names):
//   % Processor Performance  - delivered performance vs. the nominal (base) clock; > 100 when boosting
//   % Performance Limit      - performance the platform currently allows; 100 = not limited
//   Processor Frequency      - nominal frequency in MHz
//   % Processor Time         - share of time not idle
struct PerfSample {
    Result<double> performancePct, limitPct, frequencyMHz, busyPct;
};

// Throttling heuristic: limited when "% Performance Limit" is below 100 % in at least half of
// the samples. Microsoft defines the counter as the performance the processor is allowed to
// deliver, limited "by Windows power policy, or by the platform as a result of a power budget,
// overheating, or other hardware issues"; 100 means no limit. Requiring half the samples avoids
// calling a single transient reading throttling (heuristic, no authoritative threshold).
inline constexpr double kPerformanceLimitUnlimitedPct = 100.0;

struct PerfSummary {
    unsigned samples = 0;
    Result<double> busyPct;          // Average, one decimal.
    Result<double> effectiveMHz;     // Average of Processor Frequency x % Processor Performance / 100.
    Result<double> limitMinPct;      // Lowest % Performance Limit seen.
    Result<bool> limited;            // The heuristic above.
};

PerfSummary summarizePerf(const std::vector<PerfSample>& samples);

// Microcode revision from the registry's REG_BINARY "Update Revision" (8 bytes, little endian,
// the value of MSR 0x8B). Intel keeps the revision in the high 32 bits (Intel SDM vol. 3A,
// "Microcode update facilities"); AMD in the low 32 bits (patch level). "0xF4".
Result<std::wstring> microcodeRevision(std::span<const std::uint8_t> updateRevision, std::wstring_view vendor);

// ACPI thermal zone temperature (MSAcpi_ThermalZoneTemperature.CurrentTemperature, tenths of a
// Kelvin) in degrees Celsius, one decimal. Values outside 10..105 C are rejected as implausible:
// firmware often reports fixed or uninitialised values there.
Result<double> acpiZoneCelsius(std::int64_t tenthsKelvin);

}  // namespace pchc::cpu
