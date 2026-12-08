#include <string>

#include "core/compare/json_value.h"
#include "test_support.h"

using pchc::compare::JsonValue;
using pchc::compare::parseJson;

namespace {

bool parses(const std::string& s) { return parseJson(s).ok(); }

}  // namespace

TEST_CASE("json: scalars and containers") {
    auto r = parseJson(R"({"a": [1, -2, 3.5, 1e3, true, false, null, "x"], "b": {}, "c": []})");
    CHECK(r.ok());
    const JsonValue& v = *r;
    CHECK(v.isObject());
    const JsonValue* a = v.find("a");
    CHECK(a && a->isArray() && a->items.size() == 8);
    CHECK(a->items[0].isInt() && a->items[0].integer == 1);
    CHECK(a->items[1].isInt() && a->items[1].integer == -2);
    CHECK(a->items[2].type == JsonValue::Type::Double && a->items[2].real == 3.5);
    CHECK(a->items[3].type == JsonValue::Type::Double && a->items[3].real == 1000.0);
    CHECK(a->items[4].isBool() && a->items[4].boolean);
    CHECK(a->items[5].isBool() && !a->items[5].boolean);
    CHECK(a->items[6].isNull());
    CHECK(a->items[7].isString() && a->items[7].text == "x");
    CHECK(v.find("b")->isObject() && v.find("b")->members.empty());
    CHECK(v.find("missing") == nullptr);
    CHECK(a->items[0].asDouble() == 1.0);
}

TEST_CASE("json: integers keep full 64-bit precision, huge ones fall back to double") {
    auto r = parseJson("[9223372036854775807, -9223372036854775808, 9223372036854775808, 12345678901234567890]");
    CHECK(r.ok());
    CHECK(r->items[0].isInt() && r->items[0].integer == 9223372036854775807LL);
    CHECK(r->items[1].isInt());
    CHECK(r->items[2].type == JsonValue::Type::Double);
    CHECK(r->items[3].type == JsonValue::Type::Double);
    CHECK(!parses("[1e999]"));
}

TEST_CASE("json: string escapes, surrogate pairs and UTF-8") {
    auto r = parseJson("\"a\\n\\t\\\"\\\\\\/\\u00e9\\ud83d\\ude00 \xC3\xA9\"");
    CHECK(r.ok());
    CHECK(r->text == "a\n\t\"\\/\xC3\xA9\xF0\x9F\x98\x80 \xC3\xA9");
    CHECK(!parses("\"\\ud83d\""));         // Lone high surrogate.
    CHECK(!parses("\"\\ude00\""));         // Lone low surrogate.
    CHECK(!parses("\"\\ud83dx\""));
    CHECK(!parses("\"\\x\""));
    CHECK(!parses("\"\\u12\""));
    CHECK(!parses("\"\\u12G4\""));
    CHECK(!parses("\"a\nb\""));            // Raw control character.
    CHECK(!parses("\"\xC3\""));            // Truncated UTF-8.
    CHECK(!parses("\"\xC0\x80\""));        // Overlong.
    CHECK(!parses("\"\xED\xA0\x80\""));    // Encoded surrogate.
    CHECK(!parses("\"\xFF\""));
    CHECK(!parses("\"\xF4\x90\x80\x80\""));  // Above U+10FFFF.
}

TEST_CASE("json: strict syntax") {
    CHECK(parses(" \t\r\n{ } \n"));
    CHECK(parses("\xEF\xBB\xBF{}"));  // BOM is tolerated.
    CHECK(!parses(""));
    CHECK(!parses("   "));
    CHECK(!parses("{"));
    CHECK(!parses("{\"a\":1,}"));
    CHECK(!parses("[1,]"));
    CHECK(!parses("[1 2]"));
    CHECK(!parses("{'a':1}"));
    CHECK(!parses("{\"a\" 1}"));
    CHECK(!parses("{} {}"));
    CHECK(!parses("{} x"));
    CHECK(!parses("01"));
    CHECK(!parses("+1"));
    CHECK(!parses("1."));
    CHECK(!parses(".5"));
    CHECK(!parses("1e"));
    CHECK(!parses("-"));
    CHECK(!parses("NaN"));
    CHECK(!parses("Infinity"));
    CHECK(!parses("tru"));
    CHECK(!parses("nulll"));
    CHECK(!parses("// c\n{}"));
    CHECK(parses("-0"));
    CHECK(parses("0.5e-3"));
}

TEST_CASE("json: errors name the position and truncation") {
    auto r = parseJson("{\n  \"a\": 1,\n  \"b\": x\n}");
    CHECK(!r.ok());
    CHECK(r.error().find(L"line 3") != std::wstring::npos);
    auto t = parseJson("{\"a\": [1, 2");
    CHECK(!t.ok());
    CHECK(t.error().find(L"truncated") != std::wstring::npos);
}

TEST_CASE("json: nesting depth is limited, not recursed without bound") {
    std::string deep(pchc::compare::kMaxJsonDepth, '[');
    deep += std::string(pchc::compare::kMaxJsonDepth, ']');
    CHECK(parses(deep));
    std::string tooDeep(pchc::compare::kMaxJsonDepth + 1, '[');
    tooDeep += std::string(pchc::compare::kMaxJsonDepth + 1, ']');
    CHECK(!parses(tooDeep));
    CHECK(!parses(std::string(200000, '[')));  // Would overflow the stack without the limit.
}

TEST_CASE("json: every truncation of a valid document fails cleanly") {
    const std::string doc = R"({"k":[1,2.5,"s\u00e9\n",{"x":null,"y":[true,false]}],"z":"\ud83d\ude00"})";
    CHECK(parses(doc));
    for (std::size_t n = 0; n < doc.size(); ++n) CHECK(!parses(doc.substr(0, n)));
}

TEST_CASE("json: garbage and mutated input never crash") {
    const std::string doc = R"({"k":[1,2.5,"s\u00e9\n",{"x":null,"y":[true,false]}],"z":"\ud83d\ude00"})";
    unsigned state = 12345;
    auto next = [&] {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    };
    for (int i = 0; i < 4000; ++i) {
        std::string s = doc;
        const int edits = 1 + static_cast<int>(next() % 4);
        for (int e = 0; e < edits; ++e) {
            const std::size_t at = next() % s.size();
            switch (next() % 3) {
                case 0: s[at] = static_cast<char>(next() & 0xFF); break;
                case 1: s.erase(at, 1 + next() % 3); break;
                default: s.insert(at, 1, static_cast<char>(next() & 0xFF)); break;
            }
            if (s.empty()) s = "x";
        }
        (void)parseJson(s);  // Result is irrelevant; the point is no crash and no sanitizer report.
    }
    for (int i = 0; i < 500; ++i) {
        std::string s(next() % 64, ' ');
        for (char& c : s) c = static_cast<char>(next() & 0xFF);
        (void)parses(s);
    }
}
