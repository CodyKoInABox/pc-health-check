#include "core/active/load_stats.h"

#include <algorithm>
#include <cmath>

#include "core/rules/thresholds.h"

namespace pchc::active {
namespace {

double round1(double v) { return std::round(v * 10.0) / 10.0; }

}  // namespace

LoadStats summarizeLoad(std::span<const LoadSample> samples) {
    LoadStats s;
    s.samples = static_cast<unsigned>(samples.size());
    const auto none = [](const wchar_t* what) { return Result<double>::fail(what); };
    if (samples.empty()) {
        s.startMHz = s.sustainedMHz = s.dropPct = none(L"no samples were taken");
        s.limitMinPct = s.limitedSharePct = s.busyPct = s.maxZoneC = none(L"no samples were taken");
        return s;
    }

    const std::size_t n = samples.size();
    const std::size_t firstQuarter = std::max<std::size_t>(1, (n + 3) / 4);
    const std::size_t secondHalf = n / 2;

    double start = -1, sustainedSum = 0;
    std::size_t sustainedCount = 0;
    std::wstring clockError;
    for (std::size_t i = 0; i < n; ++i) {
        const auto& mhz = samples[i].effectiveMHz;
        if (!mhz) {
            if (clockError.empty()) clockError = mhz.error();
            continue;
        }
        if (i < firstQuarter) start = std::max(start, *mhz);
        if (i >= secondHalf) {
            sustainedSum += *mhz;
            ++sustainedCount;
        }
    }
    if (start > 0 && sustainedCount > 0) {
        const double sustained = sustainedSum / static_cast<double>(sustainedCount);
        s.startMHz = round1(start);
        s.sustainedMHz = round1(sustained);
        s.dropPct = round1(std::max(0.0, (start - sustained) / start * 100.0));
    } else {
        const std::wstring why = clockError.empty() ? L"too few clock readings" : clockError;
        s.startMHz = s.sustainedMHz = s.dropPct = Result<double>::fail(why);
    }

    double minLimit = 1e9, busySum = 0, maxZone = -1e9;
    std::size_t limitCount = 0, limited = 0, busyCount = 0, zoneCount = 0;
    std::wstring limitError, busyError, zoneError;
    for (const LoadSample& x : samples) {
        if (x.limitPct) {
            minLimit = std::min(minLimit, *x.limitPct);
            ++limitCount;
            if (*x.limitPct < rules::threshold::kActiveCpuUnlimitedPct) ++limited;
        } else if (limitError.empty()) {
            limitError = x.limitPct.error();
        }
        if (x.busyPct) {
            busySum += *x.busyPct;
            ++busyCount;
        } else if (busyError.empty()) {
            busyError = x.busyPct.error();
        }
        if (x.zoneC) {
            maxZone = std::max(maxZone, *x.zoneC);
            ++zoneCount;
        } else if (zoneError.empty()) {
            zoneError = x.zoneC.error();
        }
    }
    if (limitCount) {
        s.limitMinPct = round1(minLimit);
        s.limitedSharePct = round1(100.0 * static_cast<double>(limited) / static_cast<double>(limitCount));
    } else {
        s.limitMinPct = s.limitedSharePct = Result<double>::fail(limitError);
    }
    s.busyPct = busyCount ? Result<double>(round1(busySum / static_cast<double>(busyCount))) : Result<double>::fail(busyError);
    s.maxZoneC = zoneCount ? Result<double>(round1(maxZone)) : Result<double>::fail(zoneError);
    return s;
}

double zoneAbortLimitC(std::span<const double> criticalTripsC) {
    double lowest = 1e9;
    for (double t : criticalTripsC)
        if (t >= rules::threshold::kActiveZoneTripPlausibleMinC && t <= rules::threshold::kActiveZoneTripPlausibleMaxC)
            lowest = std::min(lowest, t);
    if (lowest > 1e8) return rules::threshold::kActiveZoneDefaultLimitC;
    return lowest - rules::threshold::kActiveZoneTripMarginC;
}

}  // namespace pchc::active
