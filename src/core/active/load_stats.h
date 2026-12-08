// Statistics over the samples taken during the CPU sustained-load test: the clock at the start
// of the load versus the sustained clock, how often Windows reported the processor as limited,
// and the hottest motherboard thermal zone.
#pragma once

#include <span>
#include <vector>

#include "core/result.h"

namespace pchc::active {

struct LoadSample {
    double seconds = 0;            // Since the load started.
    Result<double> effectiveMHz;   // Processor Frequency x % Processor Performance / 100.
    Result<double> limitPct;       // % Performance Limit (100 = not limited).
    Result<double> busyPct;        // % Processor Time.
    Result<double> zoneC;          // Hottest plausible ACPI thermal zone, when one was read.
};

struct LoadStats {
    unsigned samples = 0;
    Result<double> startMHz;         // Highest effective clock in the first quarter of the load.
    Result<double> sustainedMHz;     // Average effective clock over the second half.
    Result<double> dropPct;          // (start - sustained) / start, never negative.
    Result<double> limitMinPct;      // Lowest % Performance Limit.
    Result<double> limitedSharePct;  // Share of samples with % Performance Limit below 100.
    Result<double> busyPct;          // Average.
    Result<double> maxZoneC;         // Hottest zone seen.
};

LoadStats summarizeLoad(std::span<const LoadSample> samples);

// Temperature at which the load stops: 5 degrees C below the lowest critical trip point the
// firmware reports for an ACPI thermal zone (_CRT, where the OS must shut down), or 90 degrees C
// when no plausible trip point is known.
double zoneAbortLimitC(std::span<const double> criticalTripsC);

}  // namespace pchc::active
