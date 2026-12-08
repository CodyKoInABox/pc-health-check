#include "core/memory/part_number.h"

#include <string>

namespace pchc::memory {
namespace {

std::wstring upper(std::wstring_view s) {
    std::wstring out;
    for (wchar_t c : s) {
        if (c == L' ') continue;
        out.push_back(c >= L'a' && c <= L'z' ? static_cast<wchar_t>(c - L'a' + L'A') : c);
    }
    return out;
}

bool isDigit(wchar_t c) { return c >= L'0' && c <= L'9'; }
bool isLetter(wchar_t c) { return c >= L'A' && c <= L'Z'; }

// `n` decimal digits at `pos`, or nullopt.
std::optional<std::uint32_t> digitsAt(const std::wstring& s, std::size_t pos, std::size_t n) {
    if (pos + n > s.size()) return std::nullopt;
    std::uint32_t v = 0;
    for (std::size_t i = pos; i < pos + n; ++i) {
        if (!isDigit(s[i])) return std::nullopt;
        v = v * 10 + static_cast<std::uint32_t>(s[i] - L'0');
    }
    return v;
}

// Two-digit codes are hundreds of MT/s, except the speeds that are not whole hundreds.
std::uint32_t fromHundreds(std::uint32_t code) {
    switch (code) {
        case 21: return 2133;
        case 26: return 2666;
        case 29: return 2933;
        case 33: return 3333;
        case 37: return 3733;
        default: return code * 100;
    }
}

std::optional<std::uint32_t> plausible(std::optional<std::uint32_t> mts) {
    if (!mts || *mts < 1600 || *mts > 12000) return std::nullopt;
    return mts;
}

std::optional<std::uint32_t> decode(const std::wstring& p) {
    if (p.starts_with(L"KHX")) {  // KHX<4 digits>C
        const auto v = digitsAt(p, 3, 4);
        if (v && p.size() > 7 && p[7] == L'C') return v;
        return std::nullopt;
    }
    if (p.starts_with(L"KF") && p.size() > 5 && (p[2] == L'4' || p[2] == L'5')) {  // KF<gen><2 digits>C
        const auto v = digitsAt(p, 3, 2);
        if (v && p[5] == L'C') return fromHundreds(*v);
        return std::nullopt;
    }
    if ((p.starts_with(L"F4-") || p.starts_with(L"F5-")) && p.size() > 7) {  // F4-<4 digits><letter>
        const auto v = digitsAt(p, 3, 4);
        if (v && isLetter(p[7])) return v;
        return std::nullopt;
    }
    if (p.starts_with(L"CM")) {  // ...X4M/X5M<digit><letter><4 digits>C
        for (std::size_t i = p.find(L'X'); i != std::wstring::npos; i = p.find(L'X', i + 1)) {
            if (i + 9 > p.size() || (p[i + 1] != L'4' && p[i + 1] != L'5') || p[i + 2] != L'M') continue;
            if (!isDigit(p[i + 3]) || !isLetter(p[i + 4])) continue;
            const auto v = digitsAt(p, i + 5, 4);
            if (v && i + 9 < p.size() && p[i + 9] == L'C') return v;
        }
        return std::nullopt;
    }
    if (p.starts_with(L"BL") && !p.starts_with(L"BLS")) {  // BL[<n>K]<size>G<2 digits>C
        const std::size_t g = p.find(L'G');
        if (g == std::wstring::npos || g < 3 || !isDigit(p[g - 1])) return std::nullopt;
        const auto v = digitsAt(p, g + 1, 2);
        if (v && g + 3 < p.size() && p[g + 3] == L'C') return fromHundreds(*v);
        return std::nullopt;
    }
    if (p.starts_with(L"TF") || p.starts_with(L"TL") || p.starts_with(L"TD")) {  // ...G<4 digits>HC
        for (std::size_t g = p.find(L'G'); g != std::wstring::npos; g = p.find(L'G', g + 1)) {
            const auto v = digitsAt(p, g + 1, 4);
            if (v && g + 6 < p.size() && p[g + 5] == L'H' && p[g + 6] == L'C' && g > 0 && isDigit(p[g - 1])) return v;
        }
        return std::nullopt;
    }
    return std::nullopt;
}

}  // namespace

std::optional<std::uint32_t> kitSpeedFromPartNumber(std::wstring_view partNumber) {
    return plausible(decode(upper(partNumber)));
}

}  // namespace pchc::memory
