#include "core/result.h"
#include "core/text.h"
#include "test_support.h"

using namespace pchc;

TEST_CASE("utf8 round trip including 2-, 3- and 4-byte sequences") {
    const std::string utf8 = "A\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80";  // A, e-acute, euro, grinning face
    const std::wstring wide = utf8ToWide(utf8);
    CHECK(wideToUtf8(wide) == utf8);
    CHECK(wide.front() == L'A' && wide[1] == 0xE9 && wide[2] == 0x20AC);
}

TEST_CASE("malformed utf8 becomes U+FFFD and never reads out of bounds") {
    CHECK(utf8ToWide("\xFF") == std::wstring(1, wchar_t{0xFFFD}));
    CHECK(utf8ToWide("\xC3") == std::wstring(1, wchar_t{0xFFFD}));          // Truncated sequence.
    CHECK(utf8ToWide("\xC0\x80") == std::wstring(1, wchar_t{0xFFFD}));      // Overlong NUL.
    CHECK(utf8ToWide("\xED\xA0\x80") == std::wstring(1, wchar_t{0xFFFD}));  // Encoded surrogate.
    CHECK(utf8ToWide("ok\xE2\x82") == std::wstring(L"ok") + wchar_t{0xFFFD});
    CHECK(utf8ToWide("").empty());
}

TEST_CASE("utf16le decoding handles odd length and surrogate pairs") {
    const std::uint8_t ab[] = {'A', 0, 'B', 0, 0x7F};  // Trailing odd byte ignored.
    CHECK(utf16leToWide(ab) == L"AB");
    const std::uint8_t pair[] = {0x3D, 0xD8, 0x00, 0xDE};  // U+1F600
    const std::wstring w = utf16leToWide(pair);
    CHECK(wideToUtf8(w) == "\xF0\x9F\x98\x80");
    const std::uint8_t lone[] = {0x3D, 0xD8};  // Lone high surrogate.
    CHECK(wideToUtf8(utf16leToWide(lone)) == "\xEF\xBF\xBD");
}

TEST_CASE("hex pads and uppercases") {
    CHECK(hex(0) == L"0x0");
    CHECK(hex(0x80041003, 8) == L"0x80041003");
    CHECK(hex(0xAB, 4) == L"0x00AB");
    CHECK(hex(0xFFFFFFFFFFFFFFFFull) == L"0xFFFFFFFFFFFFFFFF");
}

TEST_CASE("trim, join, equalsNoCase") {
    CHECK(trim(L"  \t x y \r\n") == L"x y");
    CHECK(trim(L"").empty());
    CHECK(join({L"a", L"b", L"c"}, L"; ") == L"a; b; c");
    CHECK(join({}, L",").empty());
    CHECK(equalsNoCase(L"Caption", L"CAPTION") && !equalsNoCase(L"a", L"ab"));
}

TEST_CASE("decimal parsing detects overflow and junk") {
    CHECK(parseInt64(L"123") == 123 && parseInt64(L"-9223372036854775808") == INT64_MIN);
    CHECK(!parseInt64(L"9223372036854775808") && !parseInt64(L"-9223372036854775809"));
    CHECK(!parseInt64(L"") && !parseInt64(L"-") && !parseInt64(L" 1") && !parseInt64(L"1x"));
    CHECK(parseUInt64(L"18446744073709551615") == UINT64_MAX && !parseUInt64(L"18446744073709551616"));
}

TEST_CASE("Result carries a value or a reason") {
    Result<int> good = 5;
    CHECK(good.ok() && good.value() == 5 && good.error().empty());
    Result<int> bad = Result<int>::fail(L"Access is denied");
    CHECK(!bad && bad.error() == L"Access is denied");
    Result<int> ctx = Result<int>::fail(L"denied").withContext(L"Registry HKLM\\X");
    CHECK(ctx.error() == L"Registry HKLM\\X: denied");
    CHECK(Result<int>(7).withContext(L"ignored").value() == 7);
    Result<std::wstring> s = std::wstring(L"x");
    CHECK(s->size() == 1);
}

TEST_CASE("Result dereference operators") {
    Result<std::wstring> s = std::wstring(L"abc");
    CHECK(*s == L"abc" && s->size() == 3);
    *s = L"x";
    CHECK(s.value() == L"x");
}

TEST_CASE("a default-constructed Result is a failure saying nothing was collected") {
    Result<int> r;
    CHECK(!r.ok() && r.error() == L"not collected");
    r = Result<int>(3);
    CHECK(r.ok() && *r == 3);
}
