#include "core/export/timefmt.h"
#include "test_support.h"

using namespace pchc::exporting;

TEST_CASE("time: epoch, known dates, leap days and pre-1970") {
    CHECK(formatIsoUtc(0) == "1970-01-01T00:00:00.000Z");
    CHECK(formatIsoUtc(1'000'000'000'123LL) == "2001-09-09T01:46:40.123Z");
    CHECK(formatIsoUtc(1'765'204'745'000LL) == "2025-12-08T14:39:05.000Z");
    CHECK(formatIsoUtc(951'782'400'000LL) == "2000-02-29T00:00:00.000Z");   // Leap day in a 400-year leap year.
    CHECK(formatIsoUtc(1'709'251'199'999LL) == "2024-02-29T23:59:59.999Z");
    CHECK(formatIsoUtc(-1) == "1969-12-31T23:59:59.999Z");
    CHECK(formatIsoUtc(-86'400'000LL) == "1969-12-31T00:00:00.000Z");
    CHECK(formatDisplayUtc(1'000'000'000'123LL) == "2001-09-09 01:46:40 UTC");
}

TEST_CASE("file name: machine name and timestamp") {
    const CivilTime t{2026, 12, 8, 9, 5, 7};
    CHECK(suggestedFileName(L"DESKTOP-ABC123", t, L"html") == L"PC-Health-Check_DESKTOP-ABC123_20261208-090507.html");
    CHECK(suggestedFileName({}, t, L"json") == L"PC-Health-Check_20261208-090507.json");
}

TEST_CASE("file name: illegal characters and trimmed") {
    const CivilTime t{2026, 1, 2, 3, 4, 5};
    CHECK(suggestedFileName(L"a/b\\c:d*e?f\"g<h>i|j", t, L"txt") ==
          L"PC-Health-Check_a-b-c-d-e-f-g-h-i-j_20260102-030405.txt");
    CHECK(suggestedFileName(L"  ..host.. ", t, L"txt") == L"PC-Health-Check_host_20260102-030405.txt");
    CHECK(suggestedFileName(L"PC\u00c9", t, L"txt") == L"PC-Health-Check_PC\u00c9_20260102-030405.txt");
    CHECK(suggestedFileName(L"\x01\x02", t, L"txt") == L"PC-Health-Check_20260102-030405.txt");
    CHECK(suggestedFileName(std::wstring(100, L'x'), t, L"txt").size() ==
          std::wstring(L"PC-Health-Check_").size() + 40 + std::wstring(L"_20260102-030405.txt").size());
}
