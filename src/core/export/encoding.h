// Text encoding and escaping shared by the report exporters. Portable (no Windows headers).
//
// Reports hold UTF-16/UTF-32 `std::wstring`s (whatever `wchar_t` is on the host) and are
// written as UTF-8. Anything that is not valid Unicode (unpaired surrogates, values above
// U+10FFFF) becomes U+FFFD instead of producing invalid output.
#pragma once

#include <string>
#include <string_view>

namespace pchc::exporting {

std::string toUtf8(std::wstring_view text);
void appendUtf8(std::string& out, std::wstring_view text);

// Appends `text` as a quoted JSON string (RFC 8259): escapes quotes, backslashes and all
// control characters; non-ASCII is written as UTF-8.
void appendJsonString(std::string& out, std::wstring_view text);
void appendJsonString(std::string& out, std::string_view asciiText);

// Appends `text` escaped for HTML element content *and* quoted attribute values.
// Control characters that HTML cannot represent (C0 except tab/LF/CR, C1) become U+FFFD.
void appendHtmlEscaped(std::string& out, std::wstring_view text);
void appendHtmlEscaped(std::string& out, std::string_view utf8Text);

}  // namespace pchc::exporting
