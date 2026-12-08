#include <string>

#include "core/export/encoding.h"
#include "test_support.h"

using namespace pchc::exporting;

namespace {
std::string json(std::wstring_view s) {
    std::string out;
    appendJsonString(out, s);
    return out;
}
std::string html(std::wstring_view s) {
    std::string out;
    appendHtmlEscaped(out, s);
    return out;
}
}  // namespace

TEST_CASE("utf8: ascii, two, three and four byte sequences") {
    CHECK(toUtf8(L"abc") == "abc");
    CHECK(toUtf8(L"\u00e9") == "\xC3\xA9");                // e acute
    CHECK(toUtf8(L"\u20ac") == "\xE2\x82\xAC");            // euro sign
    CHECK(toUtf8(L"\u00b0C") == "\xC2\xB0" "C");           // degree sign
    CHECK(toUtf8(std::wstring{L"\U0001F600"}) == "\xF0\x9F\x98\x80");  // outside the BMP
    CHECK(toUtf8(std::wstring_view{L"a\0b", 3}) == std::string("a\0b", 3));
}

TEST_CASE("utf8: invalid UTF-16/32 input becomes U+FFFD, never invalid UTF-8") {
    const std::string fffd = "\xEF\xBF\xBD";
    CHECK(toUtf8(std::wstring{L'a', static_cast<wchar_t>(0xD800), L'b'}) == "a" + fffd + "b");  // lone high
    CHECK(toUtf8(std::wstring{static_cast<wchar_t>(0xDC00)}) == fffd);                           // lone low
    CHECK(toUtf8(std::wstring{static_cast<wchar_t>(0xD800)}) == fffd);                           // truncated pair
}

TEST_CASE("json: quotes, backslashes and control characters are escaped") {
    CHECK(json(L"plain") == "\"plain\"");
    CHECK(json(L"say \"hi\"") == "\"say \\\"hi\\\"\"");
    CHECK(json(L"C:\\Windows\\System32") == "\"C:\\\\Windows\\\\System32\"");
    CHECK(json(L"a\nb\r\tc") == "\"a\\nb\\r\\tc\"");
    CHECK(json(std::wstring{L'\b', L'\f', static_cast<wchar_t>(0x01), static_cast<wchar_t>(0x1f)}) ==
          "\"\\b\\f\\u0001\\u001f\"");
    CHECK(json(std::wstring_view{L"x\0y", 3}) == "\"x\\u0000y\"");
    CHECK(json(L"</script>") == "\"</script>\"");  // '/' needs no escaping in JSON.
    CHECK(json(L"\u00b0C \u20ac") == "\"\xC2\xB0" "C \xE2\x82\xAC\"");  // Non-ASCII stays UTF-8.
    CHECK(json(L"") == "\"\"");
}

TEST_CASE("json: narrow overload escapes and repairs invalid UTF-8") {
    std::string out;
    appendJsonString(out, std::string_view("a\"b\xFF"));
    CHECK(out == "\"a\\\"b\xEF\xBF\xBD\"");
}

TEST_CASE("html: markup characters and quotes are escaped") {
    CHECK(html(L"<script>alert('x') & \"y\"</script>") ==
          "&lt;script&gt;alert(&#39;x&#39;) &amp; &quot;y&quot;&lt;/script&gt;");
    CHECK(html(L"\"onmouseover=\"x") == "&quot;onmouseover=&quot;x");
    CHECK(html(L"a\tb\nc") == "a\tb\nc");
    CHECK(html(L"\u00b0C") == "\xC2\xB0" "C");
}

TEST_CASE("html: characters HTML cannot represent are replaced") {
    const std::string fffd = "\xEF\xBF\xBD";
    CHECK(html(std::wstring{L'a', static_cast<wchar_t>(0x00), static_cast<wchar_t>(0x1b), static_cast<wchar_t>(0x85)}) ==
          "a" + fffd + fffd + fffd);
    std::string out;
    appendHtmlEscaped(out, std::string_view("<\xC3\xA9\xC0\x80>"));  // valid e acute + overlong NUL
    CHECK(out == "&lt;\xC3\xA9" + fffd + fffd + "&gt;");
}
