#include "core/cim.h"
#include "core/format.h"
#include "test_support.h"

using namespace pchc;

TEST_CASE("formatUtc: epoch, leap day, end of year, pre-1970") {
    CHECK(formatUtc(0) == L"1970-01-01 00:00:00 UTC");
    CHECK(formatUtc(1582934400000ll) == L"2020-02-29 00:00:00 UTC");
    CHECK(formatUtc(1767225599000ll) == L"2025-12-31 23:59:59 UTC");
    CHECK(formatUtc(-1000) == L"1969-12-31 23:59:59 UTC");
    CHECK(formatUtcDate(1582934400999ll) == L"2020-02-29");
    CHECK(formatUtcDate(-1) == L"1969-12-31");
}

TEST_CASE("civilFromDays inverts daysFromCivil across several centuries") {
    for (int year : {1901, 1970, 1999, 2000, 2024, 2100, 2400})
        for (int month : {1, 2, 3, 12}) {
            const CivilDate d = civilFromDays(daysFromCivil(year, month, 28));
            CHECK(d.year == year && d.month == month && d.day == 28);
        }
    const CivilDate leap = civilFromDays(daysFromCivil(2024, 2, 29));
    CHECK(leap.month == 2 && leap.day == 29);
}

TEST_CASE("formatDuration picks the units that matter") {
    CHECK(formatDuration(0) == L"under 1 min" && formatDuration(59) == L"under 1 min");
    CHECK(formatDuration(5 * 60) == L"5 min");
    CHECK(formatDuration(4 * 3600 + 5 * 60) == L"4 h 5 min");
    CHECK(formatDuration(3 * 86400 + 4 * 3600 + 5 * 60 + 59) == L"3 d 4 h 5 min");
    CHECK(formatDuration(-50) == L"under 1 min");
}

TEST_CASE("formatDecimal and bytesToGiB") {
    CHECK(formatDecimal(15.94, 1) == L"15.9" && formatDecimal(2.0, 2) == L"2.00" && formatDecimal(-0.5, 0) == L"-0");
    CHECK(bytesToGiB(16ull * 1024 * 1024 * 1024) == 16.0);
    CHECK(bytesToGiB(17163091968ull) == 16.0);  // 16383 MiB reported by Windows for "16 GB".
    CHECK(bytesToGiB(0) == 0.0);
}
