// WMI/CIM value helpers that need no Windows headers.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pchc {

struct CimDateTime {
    std::int64_t unixMs = 0;  // UTC milliseconds since 1970-01-01 (microseconds are truncated).
    int utcOffsetMinutes = 0; // Offset the provider reported (local = UTC + offset).
};

// Parses a CIM_DATETIME timestamp "yyyymmddHHMMSS.mmmmmm+UUU" (25 chars). Returns nullopt
// for intervals, wildcard ('*') fields, bad ranges or the wrong shape.
std::optional<CimDateTime> parseCimDateTime(std::wstring_view s);

// Days since 1970-01-01 for a proleptic Gregorian date (year 1..9999, valid month/day).
std::int64_t daysFromCivil(int year, int month, int day);

// Plain-language text for common WBEM_E_* error codes; nullopt for codes not in the table.
std::optional<std::wstring> describeWbemError(std::uint32_t hresult);

}  // namespace pchc
