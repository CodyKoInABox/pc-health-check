#include "core/export/encoding.h"

#include <cstdint>

namespace pchc::exporting {
namespace {

constexpr char32_t kReplacement = 0xFFFD;

void putUtf8(std::string& out, char32_t cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

bool isSurrogate(char32_t c) { return c >= 0xD800 && c <= 0xDFFF; }

// Calls fn(codePoint) for each code point of a wide string, replacing invalid input.
template <class Fn>
void forEachCodePoint(std::wstring_view text, Fn&& fn) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        const auto unit = static_cast<std::uint32_t>(text[i]);
        char32_t cp = unit;
        if constexpr (sizeof(wchar_t) == 2) {
            if (unit >= 0xD800 && unit <= 0xDBFF) {  // High surrogate: needs a low one next.
                const auto next = i + 1 < text.size() ? static_cast<std::uint32_t>(text[i + 1]) : 0u;
                if (next >= 0xDC00 && next <= 0xDFFF) {
                    cp = 0x10000 + ((unit - 0xD800) << 10) + (next - 0xDC00);
                    ++i;
                } else {
                    cp = kReplacement;
                }
            } else if (unit >= 0xDC00 && unit <= 0xDFFF) {
                cp = kReplacement;  // Lone low surrogate.
            }
        } else if (isSurrogate(cp) || cp > 0x10FFFF) {
            cp = kReplacement;
        }
        fn(cp);
    }
}

// UTF-8 input (already valid or not) is decoded just enough to find control characters.
// Invalid sequences are replaced so the output stays valid UTF-8.
template <class Fn>
void forEachCodePoint(std::string_view text, Fn&& fn) {
    for (std::size_t i = 0; i < text.size();) {
        const auto b0 = static_cast<unsigned char>(text[i]);
        std::size_t len = 1;
        char32_t cp = b0;
        char32_t min = 0;
        if (b0 >= 0xC2 && b0 <= 0xDF) {
            len = 2, cp = b0 & 0x1Fu, min = 0x80;
        } else if (b0 >= 0xE0 && b0 <= 0xEF) {
            len = 3, cp = b0 & 0x0Fu, min = 0x800;
        } else if (b0 >= 0xF0 && b0 <= 0xF4) {
            len = 4, cp = b0 & 0x07u, min = 0x10000;
        } else if (b0 >= 0x80) {
            fn(kReplacement);
            ++i;
            continue;
        }
        bool ok = i + len <= text.size();
        for (std::size_t k = 1; ok && k < len; ++k) {
            const auto b = static_cast<unsigned char>(text[i + k]);
            ok = (b & 0xC0) == 0x80;
            cp = (cp << 6) | (b & 0x3Fu);
        }
        if (!ok || cp < min || cp > 0x10FFFF || isSurrogate(cp)) {
            fn(kReplacement);
            ++i;
            continue;
        }
        fn(cp);
        i += len;
    }
}

void putJsonChar(std::string& out, char32_t cp) {
    switch (cp) {
        case U'"': out += "\\\""; return;
        case U'\\': out += "\\\\"; return;
        case U'\n': out += "\\n"; return;
        case U'\r': out += "\\r"; return;
        case U'\t': out += "\\t"; return;
        case U'\b': out += "\\b"; return;
        case U'\f': out += "\\f"; return;
        default: break;
    }
    if (cp < 0x20) {
        static constexpr char kHex[] = "0123456789abcdef";
        out += "\\u00";
        out.push_back(kHex[(cp >> 4) & 0xF]);
        out.push_back(kHex[cp & 0xF]);
        return;
    }
    putUtf8(out, cp);
}

void putHtmlChar(std::string& out, char32_t cp) {
    switch (cp) {
        case U'&': out += "&amp;"; return;
        case U'<': out += "&lt;"; return;
        case U'>': out += "&gt;"; return;
        case U'"': out += "&quot;"; return;
        case U'\'': out += "&#39;"; return;
        case U'\t':
        case U'\n':
        case U'\r': out.push_back(static_cast<char>(cp)); return;
        default: break;
    }
    if (cp < 0x20 || (cp >= 0x7F && cp <= 0x9F)) cp = kReplacement;
    putUtf8(out, cp);
}

}  // namespace

std::string toUtf8(std::wstring_view text) {
    std::string out;
    appendUtf8(out, text);
    return out;
}

void appendUtf8(std::string& out, std::wstring_view text) {
    out.reserve(out.size() + text.size());
    forEachCodePoint(text, [&](char32_t cp) { putUtf8(out, cp); });
}

void appendJsonString(std::string& out, std::wstring_view text) {
    out.push_back('"');
    forEachCodePoint(text, [&](char32_t cp) { putJsonChar(out, cp); });
    out.push_back('"');
}

void appendJsonString(std::string& out, std::string_view asciiText) {
    out.push_back('"');
    forEachCodePoint(asciiText, [&](char32_t cp) { putJsonChar(out, cp); });
    out.push_back('"');
}

void appendHtmlEscaped(std::string& out, std::wstring_view text) {
    forEachCodePoint(text, [&](char32_t cp) { putHtmlChar(out, cp); });
}

void appendHtmlEscaped(std::string& out, std::string_view utf8Text) {
    forEachCodePoint(utf8Text, [&](char32_t cp) { putHtmlChar(out, cp); });
}

}  // namespace pchc::exporting
