#include "core/format.h"

#include <cmath>
#include <cstdio>

namespace pchc {
namespace {

std::wstring two(int v) {
    std::wstring s = std::to_wstring(v);
    return s.size() < 2 ? L"0" + s : s;
}

}  // namespace

CivilDate civilFromDays(std::int64_t z) {
    // Howard Hinnant's civil_from_days.
    z += 719468;
    const std::int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const auto doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;
    return CivilDate{static_cast<int>(y + (m <= 2)), static_cast<int>(m), static_cast<int>(d)};
}

std::wstring formatUtcDate(std::int64_t unixMs) {
    std::int64_t seconds = unixMs / 1000;
    if (unixMs % 1000 < 0) --seconds;  // Floor for pre-1970 values.
    std::int64_t days = seconds / 86400;
    if (seconds % 86400 < 0) --days;
    const CivilDate d = civilFromDays(days);
    return std::to_wstring(d.year) + L"-" + two(d.month) + L"-" + two(d.day);
}

std::wstring formatUtc(std::int64_t unixMs) {
    std::int64_t seconds = unixMs / 1000;
    if (unixMs % 1000 < 0) --seconds;
    std::int64_t days = seconds / 86400;
    std::int64_t rest = seconds % 86400;
    if (rest < 0) {
        rest += 86400;
        --days;
    }
    const CivilDate d = civilFromDays(days);
    return std::to_wstring(d.year) + L"-" + two(d.month) + L"-" + two(d.day) + L" " + two(static_cast<int>(rest / 3600)) +
           L":" + two(static_cast<int>(rest % 3600 / 60)) + L":" + two(static_cast<int>(rest % 60)) + L" UTC";
}

std::wstring formatDuration(std::int64_t seconds) {
    if (seconds < 0) seconds = 0;
    const std::int64_t days = seconds / 86400, hours = seconds % 86400 / 3600, minutes = seconds % 3600 / 60;
    if (days > 0) return std::to_wstring(days) + L" d " + std::to_wstring(hours) + L" h " + std::to_wstring(minutes) + L" min";
    if (hours > 0) return std::to_wstring(hours) + L" h " + std::to_wstring(minutes) + L" min";
    if (minutes > 0) return std::to_wstring(minutes) + L" min";
    return L"under 1 min";
}

std::wstring formatDecimal(double value, int decimals) {
    if (std::isnan(value)) return L"NaN";
    if (std::isinf(value)) return value > 0 ? L"Inf" : L"-Inf";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, value);  // The app never calls setlocale: '.' always.
    return std::wstring(buf, buf + std::char_traits<char>::length(buf));
}

double bytesToGiB(std::uint64_t bytes) {
    const double gib = static_cast<double>(bytes) / (1024.0 * 1024.0 * 1024.0);
    return std::round(gib * 10.0) / 10.0;
}

}  // namespace pchc
