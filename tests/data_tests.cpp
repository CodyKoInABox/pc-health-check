#include "core/cim.h"
#include "core/registry_data.h"
#include "core/text.h"
#include "test_support.h"

using namespace pchc;
using Bytes = std::vector<std::uint8_t>;

namespace {
Bytes utf16(const std::wstring& s, bool terminator) {
    Bytes out;
    for (wchar_t c : s) {
        out.push_back(static_cast<std::uint8_t>(c & 0xFF));
        out.push_back(static_cast<std::uint8_t>((c >> 8) & 0xFF));
    }
    if (terminator) out.insert(out.end(), {0, 0});
    return out;
}
std::wstring asString(const Result<Value>& r) { return r ? formatValue(r.value()) : L"<fail: " + r.error() + L">"; }
}  // namespace

TEST_CASE("REG_SZ: with, without and with early NUL terminator") {
    CHECK(decodeRegString(utf16(L"Windows 11 Pro", true)) == L"Windows 11 Pro");
    CHECK(decodeRegString(utf16(L"NoTerminator", false)) == L"NoTerminator");
    Bytes junk = utf16(L"abc", true);
    const Bytes tail = utf16(L"garbage", true);
    junk.insert(junk.end(), tail.begin(), tail.end());
    CHECK(decodeRegString(junk) == L"abc");  // Stops at the first NUL.
    CHECK(decodeRegString(Bytes{}).empty());
}

TEST_CASE("REG_MULTI_SZ: list, empty entries end it, missing final terminator") {
    Bytes b = utf16(L"one", true);
    for (const wchar_t* s : {L"two", L"three"}) {
        const Bytes part = utf16(s, true);
        b.insert(b.end(), part.begin(), part.end());
    }
    b.insert(b.end(), {0, 0});
    const auto list = decodeRegMultiString(b);
    CHECK(list.size() == 3 && list[0] == L"one" && list[2] == L"three");
    CHECK(decodeRegMultiString(utf16(L"solo", false)).size() == 1);
    CHECK(decodeRegMultiString(Bytes{0, 0}).empty() && decodeRegMultiString(Bytes{}).empty());
    CHECK(asString(decodeRegValue(kRegMultiSz, b)) == L"one; two; three");
}

TEST_CASE("REG_DWORD / QWORD sizes are enforced and values are exact") {
    CHECK(asString(decodeRegValue(kRegDword, Bytes{0x78, 0x56, 0x34, 0x12})) == std::to_wstring(0x12345678));
    CHECK(asString(decodeRegValue(kRegDword, Bytes{0xFF, 0xFF, 0xFF, 0xFF})) == L"4294967295");  // Not -1.
    CHECK(asString(decodeRegValue(kRegDwordBigEndian, Bytes{0x12, 0x34, 0x56, 0x78})) == std::to_wstring(0x12345678));
    CHECK(!decodeRegValue(kRegDword, Bytes{1, 2, 3}).ok());
    CHECK(!decodeRegValue(kRegQword, Bytes{1, 2, 3, 4}).ok());
    CHECK(asString(decodeRegValue(kRegQword, Bytes{1, 0, 0, 0, 0, 0, 0, 0})) == L"1");
    // Above INT64_MAX: keep the exact decimal text instead of wrapping to a negative number.
    CHECK(asString(decodeRegValue(kRegQword, Bytes{0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF})) == L"18446744073709551615");
}

TEST_CASE("binary and unsupported registry types") {
    CHECK(asString(decodeRegValue(kRegBinary, Bytes{0x00, 0xAB, 0xFF})) == L"00 AB FF");
    CHECK(asString(decodeRegValue(kRegBinary, Bytes{})).empty());
    CHECK(!decodeRegValue(9999, Bytes{1}).ok());
    CHECK(regTypeName(kRegMultiSz) == L"REG_MULTI_SZ" && regTypeName(77) == L"unknown registry type");
}

TEST_CASE("CIM datetime: UTC conversion, offsets, leap days") {
    const auto epoch = parseCimDateTime(L"19700101000000.000000+000");
    CHECK(epoch && epoch->unixMs == 0);
    const auto leap = parseCimDateTime(L"20200229000000.000000+000");
    CHECK(leap && leap->unixMs == 1582934400000ll);
    // 12:00 local at UTC+60 min is 11:00 UTC.
    const auto plus = parseCimDateTime(L"20240131120000.500000+060");
    const auto base = parseCimDateTime(L"20240131110000.500000+000");
    CHECK(plus && base && plus->unixMs == base->unixMs && plus->utcOffsetMinutes == 60);
    CHECK(base->unixMs % 1000 == 500);
    const auto minus = parseCimDateTime(L"20240131120000.000000-180");  // Sao Paulo.
    CHECK(minus && minus->unixMs == parseCimDateTime(L"20240131150000.000000+000")->unixMs);
    CHECK(daysFromCivil(2000, 3, 1) - daysFromCivil(2000, 2, 28) == 2);  // 2000 is a leap year.
    CHECK(daysFromCivil(1969, 12, 31) == -1);
}

TEST_CASE("CIM datetime: intervals, wildcards and bad ranges are rejected, not guessed") {
    CHECK(!parseCimDateTime(L"00000001120000.000000:000"));   // Interval.
    CHECK(!parseCimDateTime(L"2024****120000.000000+000"));    // Wildcards.
    CHECK(!parseCimDateTime(L"20241301000000.000000+000"));    // Month 13.
    CHECK(!parseCimDateTime(L"20230229000000.000000+000"));    // Not a leap year.
    CHECK(!parseCimDateTime(L"20240131250000.000000+000"));    // Hour 25.
    CHECK(!parseCimDateTime(L"20240131000000.000000") && !parseCimDateTime(L""));
}

TEST_CASE("WBEM error descriptions") {
    CHECK(describeWbemError(0x80041003).value_or(L"").find(L"Access denied") == 0);
    CHECK(describeWbemError(0x8004100E).has_value() && describeWbemError(0x80041010).has_value());
    CHECK(!describeWbemError(0x12345678).has_value());
}
