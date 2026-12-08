// Locale-independent formatting for report values (no Windows headers, no <locale>).
#pragma once

#include <cstdint>
#include <string>

namespace pchc {

// Civil date from days since 1970-01-01 (inverse of daysFromCivil).
struct CivilDate {
    int year, month, day;
};
CivilDate civilFromDays(std::int64_t days);

// "2026-12-08 14:03:21 UTC". Times are shown in UTC so reports compare across machines
// and time zones; the zone is part of the text so nobody has to guess.
std::wstring formatUtc(std::int64_t unixMs);
// "2026-12-08" (date only, UTC).
std::wstring formatUtcDate(std::int64_t unixMs);

// "3 d 4 h 5 min", "4 h 5 min", "5 min", "under 1 min". Negative input is treated as 0.
std::wstring formatDuration(std::int64_t seconds);

// Fixed number of decimals with '.' as the separator, e.g. formatDecimal(15.94, 1) == "15.9".
std::wstring formatDecimal(double value, int decimals);

// Bytes to GiB rounded to one decimal, as a double suitable for a numeric property.
double bytesToGiB(std::uint64_t bytes);

}  // namespace pchc
