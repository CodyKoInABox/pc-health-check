// A strict, tiny JSON syntax checker (RFC 8259) so tests can assert that exported documents
// are well formed without a JSON library. Returns true when `text` is exactly one value.
#pragma once

#include <cctype>
#include <string_view>

namespace pchc::test {

class JsonChecker {
public:
    static bool valid(std::string_view text) {
        JsonChecker c{text};
        c.ws();
        if (!c.value()) return false;
        c.ws();
        return c.pos_ == text.size();
    }

private:
    explicit JsonChecker(std::string_view t) : s_(t) {}

    bool eof() const { return pos_ >= s_.size(); }
    char peek() const { return eof() ? '\0' : s_[pos_]; }
    void ws() {
        while (!eof() && (peek() == ' ' || peek() == '\n' || peek() == '\t' || peek() == '\r')) ++pos_;
    }
    bool lit(std::string_view w) {
        if (s_.substr(pos_, w.size()) != w) return false;
        pos_ += w.size();
        return true;
    }
    bool value() {
        if (++depth_ > 64) return false;
        bool ok = false;
        switch (peek()) {
            case '{': ok = object(); break;
            case '[': ok = array(); break;
            case '"': ok = string(); break;
            case 't': ok = lit("true"); break;
            case 'f': ok = lit("false"); break;
            case 'n': ok = lit("null"); break;
            default: ok = number(); break;
        }
        --depth_;
        return ok;
    }
    bool object() {
        ++pos_;
        ws();
        if (peek() == '}') return ++pos_, true;
        for (;;) {
            ws();
            if (peek() != '"' || !string()) return false;
            ws();
            if (peek() != ':') return false;
            ++pos_;
            ws();
            if (!value()) return false;
            ws();
            if (peek() == ',') { ++pos_; continue; }
            if (peek() == '}') return ++pos_, true;
            return false;
        }
    }
    bool array() {
        ++pos_;
        ws();
        if (peek() == ']') return ++pos_, true;
        for (;;) {
            ws();
            if (!value()) return false;
            ws();
            if (peek() == ',') { ++pos_; continue; }
            if (peek() == ']') return ++pos_, true;
            return false;
        }
    }
    bool string() {
        ++pos_;
        while (!eof()) {
            const auto c = static_cast<unsigned char>(s_[pos_++]);
            if (c == '"') return true;
            if (c < 0x20) return false;  // Raw control characters are not allowed.
            if (c == '\\') {
                if (eof()) return false;
                const char e = s_[pos_++];
                if (e == 'u') {
                    for (int i = 0; i < 4; ++i)
                        if (eof() || !std::isxdigit(static_cast<unsigned char>(s_[pos_++]))) return false;
                } else if (std::string_view("\"\\/bfnrt").find(e) == std::string_view::npos) {
                    return false;
                }
            }
        }
        return false;
    }
    bool digits() {
        const auto start = pos_;
        while (std::isdigit(static_cast<unsigned char>(peek()))) ++pos_;
        return pos_ > start;
    }
    bool number() {
        if (peek() == '-') ++pos_;
        if (peek() == '0') ++pos_;
        else if (!digits()) return false;
        if (peek() == '.') { ++pos_; if (!digits()) return false; }
        if (peek() == 'e' || peek() == 'E') {
            ++pos_;
            if (peek() == '+' || peek() == '-') ++pos_;
            if (!digits()) return false;
        }
        return true;
    }

    std::string_view s_;
    std::size_t pos_ = 0;
    int depth_ = 0;
};

}  // namespace pchc::test
