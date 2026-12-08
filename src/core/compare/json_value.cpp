#include "core/compare/json_value.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace pchc::compare {

const JsonValue* JsonValue::find(std::string_view key) const noexcept {
    if (type != Type::Object) return nullptr;
    for (const auto& m : members)
        if (m.first == key) return &m.second;
    return nullptr;
}

namespace {

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    Result<JsonValue> run() {
        if (s_.starts_with("\xEF\xBB\xBF")) pos_ = 3;
        skipSpace();
        if (atEnd()) return fail(L"the file is empty");
        JsonValue v;
        if (!value(v, 0)) return fail(error_);
        skipSpace();
        if (!atEnd()) return fail(L"unexpected data after the end of the JSON document");
        return v;
    }

private:
    std::string_view s_;
    std::size_t pos_ = 0;
    std::wstring error_;

    bool atEnd() const { return pos_ >= s_.size(); }
    char peek() const { return s_[pos_]; }

    Result<JsonValue> fail(std::wstring message) const {
        std::size_t line = 1, col = 1;
        const std::size_t at = pos_ < s_.size() ? pos_ : s_.size();
        for (std::size_t i = 0; i < at; ++i) {
            if (s_[i] == '\n') {
                ++line;
                col = 1;
            } else if ((static_cast<unsigned char>(s_[i]) & 0xC0) != 0x80) {
                ++col;  // Count characters, not UTF-8 continuation bytes.
            }
        }
        message += L" (line " + std::to_wstring(line) + L", column " + std::to_wstring(col) + L")";
        return Result<JsonValue>::fail(std::move(message));
    }

    bool err(const wchar_t* message) {
        error_ = message;
        return false;
    }

    void skipSpace() {
        while (!atEnd() && (peek() == ' ' || peek() == '\t' || peek() == '\n' || peek() == '\r')) ++pos_;
    }

    bool literal(std::string_view word) {
        if (s_.substr(pos_, word.size()) != word) return false;
        pos_ += word.size();
        return true;
    }

    bool value(JsonValue& out, int depth) {
        if (atEnd()) return err(L"the file ends in the middle of a value (it may be truncated)");
        switch (peek()) {
            case '{': return object(out, depth);
            case '[': return array(out, depth);
            case '"':
                out.type = JsonValue::Type::String;
                return string(out.text);
            case 't':
                if (!literal("true")) return err(L"invalid value");
                out.type = JsonValue::Type::Bool;
                out.boolean = true;
                return true;
            case 'f':
                if (!literal("false")) return err(L"invalid value");
                out.type = JsonValue::Type::Bool;
                out.boolean = false;
                return true;
            case 'n':
                if (!literal("null")) return err(L"invalid value");
                out.type = JsonValue::Type::Null;
                return true;
            default: return number(out);
        }
    }

    bool object(JsonValue& out, int depth) {
        if (depth >= kMaxJsonDepth) return err(L"the JSON is nested too deeply");
        ++pos_;  // '{'
        out.type = JsonValue::Type::Object;
        skipSpace();
        if (!atEnd() && peek() == '}') {
            ++pos_;
            return true;
        }
        for (;;) {
            skipSpace();
            if (atEnd()) return err(L"the file ends inside an object (it may be truncated)");
            if (peek() != '"') return err(L"expected a quoted member name");
            std::string key;
            if (!string(key)) return false;
            skipSpace();
            if (atEnd() || peek() != ':') return err(L"expected ':' after a member name");
            ++pos_;
            skipSpace();
            JsonValue v;
            if (!value(v, depth + 1)) return false;
            out.members.emplace_back(std::move(key), std::move(v));
            skipSpace();
            if (atEnd()) return err(L"the file ends inside an object (it may be truncated)");
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == '}') {
                ++pos_;
                return true;
            }
            return err(L"expected ',' or '}'");
        }
    }

    bool array(JsonValue& out, int depth) {
        if (depth >= kMaxJsonDepth) return err(L"the JSON is nested too deeply");
        ++pos_;  // '['
        out.type = JsonValue::Type::Array;
        skipSpace();
        if (!atEnd() && peek() == ']') {
            ++pos_;
            return true;
        }
        for (;;) {
            skipSpace();
            JsonValue v;
            if (!value(v, depth + 1)) return false;
            out.items.push_back(std::move(v));
            skipSpace();
            if (atEnd()) return err(L"the file ends inside an array (it may be truncated)");
            if (peek() == ',') {
                ++pos_;
                continue;
            }
            if (peek() == ']') {
                ++pos_;
                return true;
            }
            return err(L"expected ',' or ']'");
        }
    }

    static int hexDigit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    bool hex4(std::uint32_t& out) {
        if (pos_ + 4 > s_.size()) return err(L"the file ends inside a \\u escape (it may be truncated)");
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const int d = hexDigit(s_[pos_ + static_cast<std::size_t>(i)]);
            if (d < 0) return err(L"invalid \\u escape");
            out = out * 16 + static_cast<std::uint32_t>(d);
        }
        pos_ += 4;
        return true;
    }

    static void appendCodePoint(std::string& out, std::uint32_t cp) {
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

    // Validates one UTF-8 sequence starting at pos_ (lead byte >= 0x80) and copies it.
    bool utf8Sequence(std::string& out) {
        const auto b0 = static_cast<unsigned char>(s_[pos_]);
        std::size_t len = 0;
        std::uint32_t cp = 0;
        if (b0 >= 0xC2 && b0 <= 0xDF) {
            len = 2;
            cp = b0 & 0x1Fu;
        } else if (b0 >= 0xE0 && b0 <= 0xEF) {
            len = 3;
            cp = b0 & 0x0Fu;
        } else if (b0 >= 0xF0 && b0 <= 0xF4) {
            len = 4;
            cp = b0 & 0x07u;
        } else {
            return err(L"invalid UTF-8 in a string");
        }
        if (pos_ + len > s_.size()) return err(L"invalid UTF-8 in a string");
        for (std::size_t i = 1; i < len; ++i) {
            const auto b = static_cast<unsigned char>(s_[pos_ + i]);
            if ((b & 0xC0) != 0x80) return err(L"invalid UTF-8 in a string");
            cp = (cp << 6) | (b & 0x3Fu);
        }
        const bool overlong = (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000);
        if (overlong || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return err(L"invalid UTF-8 in a string");
        out.append(s_.substr(pos_, len));
        pos_ += len;
        return true;
    }

    bool string(std::string& out) {
        ++pos_;  // Opening quote.
        for (;;) {
            if (atEnd()) return err(L"the file ends inside a string (it may be truncated)");
            const auto c = static_cast<unsigned char>(peek());
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (c < 0x20) return err(L"a control character inside a string");
            if (c >= 0x80) {
                if (!utf8Sequence(out)) return false;
                continue;
            }
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                ++pos_;
                continue;
            }
            ++pos_;
            if (atEnd()) return err(L"the file ends inside a string (it may be truncated)");
            const char e = peek();
            ++pos_;
            switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    std::uint32_t cp = 0;
                    if (!hex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {  // High surrogate: a low one must follow.
                        if (s_.substr(pos_, 2) != "\\u") return err(L"unpaired surrogate in a \\u escape");
                        pos_ += 2;
                        std::uint32_t low = 0;
                        if (!hex4(low)) return false;
                        if (low < 0xDC00 || low > 0xDFFF) return err(L"unpaired surrogate in a \\u escape");
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return err(L"unpaired surrogate in a \\u escape");
                    }
                    appendCodePoint(out, cp);
                    break;
                }
                default: return err(L"invalid escape sequence in a string");
            }
        }
    }

    static bool isDigit(char c) { return c >= '0' && c <= '9'; }

    bool number(JsonValue& out) {
        const std::size_t start = pos_;
        bool integral = true;
        if (!atEnd() && peek() == '-') ++pos_;
        if (atEnd()) return err(L"the file ends inside a number (it may be truncated)");
        if (peek() == '0') {
            ++pos_;
        } else if (peek() >= '1' && peek() <= '9') {
            while (!atEnd() && isDigit(peek())) ++pos_;
        } else {
            pos_ = start;
            return err(L"invalid value");
        }
        if (!atEnd() && peek() == '.') {
            integral = false;
            ++pos_;
            if (atEnd() || !isDigit(peek())) return err(L"invalid number: digits expected after '.'");
            while (!atEnd() && isDigit(peek())) ++pos_;
        }
        if (!atEnd() && (peek() == 'e' || peek() == 'E')) {
            integral = false;
            ++pos_;
            if (!atEnd() && (peek() == '+' || peek() == '-')) ++pos_;
            if (atEnd() || !isDigit(peek())) return err(L"invalid number: digits expected in the exponent");
            while (!atEnd() && isDigit(peek())) ++pos_;
        }
        const std::string token(s_.substr(start, pos_ - start));
        if (integral) {
            errno = 0;
            char* end = nullptr;
            const long long v = std::strtoll(token.c_str(), &end, 10);
            if (errno == 0 && end == token.c_str() + token.size()) {
                out.type = JsonValue::Type::Int;
                out.integer = v;
                return true;
            }
        }
        errno = 0;
        const double d = std::strtod(token.c_str(), nullptr);
        if (!std::isfinite(d)) return err(L"number out of range");
        out.type = JsonValue::Type::Double;
        out.real = d;
        return true;
    }
};

}  // namespace

Result<JsonValue> parseJson(std::string_view document) { return Parser(document).run(); }

}  // namespace pchc::compare
