#include "core/events/xml.h"

#include <cstdint>

namespace pchc::xml {
namespace {

constexpr int kMaxDepth = 64;

std::wstring_view localName(std::wstring_view qualified) {
    const std::size_t colon = qualified.find(L':');
    return colon == std::wstring_view::npos ? qualified : qualified.substr(colon + 1);
}

bool isSpace(wchar_t c) { return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n'; }
bool isNameChar(wchar_t c) {
    return (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') || c == L'_' ||
           c == L':' || c == L'-' || c == L'.' || c > 0x7F;
}

void appendCodePoint(std::wstring& out, std::uint32_t cp) {
    if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) cp = 0xFFFD;
    if constexpr (sizeof(wchar_t) == 2) {
        if (cp >= 0x10000) {
            cp -= 0x10000;
            out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
            out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
            return;
        }
    }
    out.push_back(static_cast<wchar_t>(cp));
}

class Parser {
public:
    explicit Parser(std::wstring_view s) : s_(s) {}

    Result<Element> document() {
        skipMisc();
        if (!startsWith(L"<")) return fail(L"no root element");
        Element root;
        if (!element(root, 0)) return fail(error_);
        skipMisc();
        if (pos_ != s_.size()) return fail(L"content after the root element");
        return root;
    }

private:
    Result<Element> fail(const std::wstring& why) {
        return Result<Element>::fail(L"Malformed event XML at offset " + std::to_wstring(pos_) + L": " + why);
    }
    bool error(const wchar_t* why) {
        if (error_.empty()) error_ = why;
        return false;
    }
    bool startsWith(std::wstring_view p) const { return s_.substr(pos_, p.size()) == p; }
    void skipSpace() {
        while (pos_ < s_.size() && isSpace(s_[pos_])) ++pos_;
    }
    bool skipPast(std::wstring_view end) {
        const std::size_t at = s_.find(end, pos_);
        if (at == std::wstring_view::npos) return false;
        pos_ = at + end.size();
        return true;
    }
    // Whitespace, comments and processing instructions outside the root element.
    void skipMisc() {
        for (;;) {
            skipSpace();
            if (startsWith(L"<?")) {
                if (!skipPast(L"?>")) return;
            } else if (startsWith(L"<!--")) {
                if (!skipPast(L"-->")) return;
            } else {
                return;
            }
        }
    }
    bool name(std::wstring& out) {
        const std::size_t start = pos_;
        while (pos_ < s_.size() && isNameChar(s_[pos_])) ++pos_;
        if (pos_ == start) return error(L"expected a name");
        out.assign(s_.substr(start, pos_ - start));
        return true;
    }
    // Decodes character data up to (not including) `stop`; entities are expanded.
    bool chars(std::wstring& out, wchar_t stop) {
        while (pos_ < s_.size() && s_[pos_] != stop) {
            const wchar_t c = s_[pos_];
            if (c == L'&') {
                if (!entity(out)) return false;
                continue;
            }
            if (stop != L'<' && c == L'<') return error(L"'<' in an attribute value");
            out.push_back(c);
            ++pos_;
        }
        return true;
    }
    bool entity(std::wstring& out) {
        const std::size_t semi = s_.find(L';', pos_);
        if (semi == std::wstring_view::npos || semi - pos_ > 12) return error(L"unterminated entity");
        const std::wstring_view e = s_.substr(pos_ + 1, semi - pos_ - 1);
        pos_ = semi + 1;
        if (e == L"amp") out.push_back(L'&');
        else if (e == L"lt") out.push_back(L'<');
        else if (e == L"gt") out.push_back(L'>');
        else if (e == L"quot") out.push_back(L'"');
        else if (e == L"apos") out.push_back(L'\'');
        else if (e.size() >= 2 && e[0] == L'#') {
            const bool hexForm = e[1] == L'x' || e[1] == L'X';
            std::uint32_t cp = 0;
            const std::wstring_view digits = e.substr(hexForm ? 2 : 1);
            if (digits.empty()) return error(L"empty character reference");
            for (wchar_t d : digits) {
                std::uint32_t v;
                if (d >= L'0' && d <= L'9') v = static_cast<std::uint32_t>(d - L'0');
                else if (hexForm && d >= L'a' && d <= L'f') v = static_cast<std::uint32_t>(d - L'a' + 10);
                else if (hexForm && d >= L'A' && d <= L'F') v = static_cast<std::uint32_t>(d - L'A' + 10);
                else return error(L"bad character reference");
                cp = cp * (hexForm ? 16u : 10u) + v;
                if (cp > 0x10FFFF) return error(L"character reference out of range");
            }
            appendCodePoint(out, cp);
        } else {
            return error(L"unknown entity");
        }
        return true;
    }
    bool attributes(Element& e) {
        for (;;) {
            skipSpace();
            if (pos_ >= s_.size()) return error(L"unterminated start tag");
            if (s_[pos_] == L'>' || startsWith(L"/>")) return true;
            std::wstring key;
            if (!name(key)) return false;
            skipSpace();
            if (pos_ >= s_.size() || s_[pos_] != L'=') return error(L"expected '=' after an attribute name");
            ++pos_;
            skipSpace();
            if (pos_ >= s_.size() || (s_[pos_] != L'"' && s_[pos_] != L'\'')) return error(L"expected a quoted value");
            const wchar_t quote = s_[pos_++];
            std::wstring value;
            if (!chars(value, quote)) return false;
            if (pos_ >= s_.size()) return error(L"unterminated attribute value");
            ++pos_;  // Closing quote.
            e.attributes.emplace_back(std::wstring(localName(key)), std::move(value));
        }
    }
    bool element(Element& e, int depth) {
        if (depth > kMaxDepth) return error(L"elements nested too deeply");
        ++pos_;  // '<'
        std::wstring qname;
        if (!name(qname)) return false;
        e.name.assign(localName(qname));
        if (!attributes(e)) return false;
        if (startsWith(L"/>")) {
            pos_ += 2;
            return true;
        }
        ++pos_;  // '>'
        for (;;) {
            if (pos_ >= s_.size()) return error(L"unterminated element");
            if (startsWith(L"</")) {
                pos_ += 2;
                std::wstring closing;
                if (!name(closing)) return false;
                if (closing != qname) return error(L"mismatched end tag");
                skipSpace();
                if (pos_ >= s_.size() || s_[pos_] != L'>') return error(L"expected '>'");
                ++pos_;
                return true;
            }
            if (startsWith(L"<!--")) {
                if (!skipPast(L"-->")) return error(L"unterminated comment");
            } else if (startsWith(L"<![CDATA[")) {
                pos_ += 9;
                const std::size_t end = s_.find(L"]]>", pos_);
                if (end == std::wstring_view::npos) return error(L"unterminated CDATA");
                e.text.append(s_.substr(pos_, end - pos_));
                pos_ = end + 3;
            } else if (startsWith(L"<?")) {
                if (!skipPast(L"?>")) return error(L"unterminated processing instruction");
            } else if (s_[pos_] == L'<') {
                e.children.emplace_back();
                if (!element(e.children.back(), depth + 1)) return false;
            } else {
                if (!chars(e.text, L'<')) return false;
            }
        }
    }

    std::wstring_view s_;
    std::size_t pos_ = 0;
    std::wstring error_;
};

}  // namespace

const Element* Element::child(std::wstring_view localNameWanted) const {
    for (const Element& c : children)
        if (c.name == localNameWanted) return &c;
    return nullptr;
}

const std::wstring* Element::attribute(std::wstring_view localNameWanted) const {
    for (const auto& [k, v] : attributes)
        if (k == localNameWanted) return &v;
    return nullptr;
}

Result<Element> parse(std::wstring_view document) { return Parser(document).document(); }

}  // namespace pchc::xml
