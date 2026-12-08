// Time and file-name formatting for reports. Portable and locale independent.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace pchc::exporting {

// Broken-down calendar time (no time zone attached).
struct CivilTime {
    int year = 1970, month = 1, day = 1, hour = 0, minute = 0, second = 0;
};

// Unix milliseconds -> calendar time in UTC (proleptic Gregorian). Negative values work.
CivilTime civilFromUnixMs(std::int64_t unixMs);

// "2026-12-08T14:39:05.123Z" (ISO 8601, used in JSON).
std::string formatIsoUtc(std::int64_t unixMs);
// "2026-12-08 14:39:05 UTC" (human readable, used in HTML and text).
std::string formatDisplayUtc(std::int64_t unixMs);

// Default name offered by the Save dialog: "PC-Health-Check_<machine>_<yyyymmdd-hhmmss>.<ext>".
// The machine name is reduced to characters that are legal in Windows file names; a missing
// name is omitted. `ext` is given without the dot.
std::wstring suggestedFileName(std::wstring_view machineName, const CivilTime& localTime, std::wstring_view ext);

}  // namespace pchc::exporting
