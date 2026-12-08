// Small portable text helpers (no Windows headers, no locale dependence).
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pchc {

// Strict-enough UTF-8 decoding: malformed sequences become U+FFFD, never an error.
std::wstring utf8ToWide(std::string_view utf8);
std::string wideToUtf8(std::wstring_view wide);
// UTF-16LE bytes (as stored in the registry, WMI blobs...), independent of sizeof(wchar_t).
// A trailing odd byte is ignored.
std::wstring utf16leToWide(std::span<const std::uint8_t> bytes);

// "0x" + uppercase hex, zero-padded to at least `minDigits` digits.
std::wstring hex(std::uint64_t value, int minDigits = 0);

std::wstring_view trim(std::wstring_view s);
std::wstring join(const std::vector<std::wstring>& parts, std::wstring_view separator);
// ASCII-only case-insensitive comparison (registry/WMI names are ASCII in practice).
bool equalsNoCase(std::wstring_view a, std::wstring_view b);

// Decimal parsing with overflow detection; whitespace around the number is not accepted.
std::optional<std::int64_t> parseInt64(std::wstring_view s);
std::optional<std::uint64_t> parseUInt64(std::wstring_view s);

}  // namespace pchc
