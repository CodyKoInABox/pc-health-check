// A small strict JSON (RFC 8259) parser for reading back saved reports. Portable, no
// dependencies, never throws and never recurses deeper than `kMaxDepth`, so hostile or
// damaged files fail with a message instead of crashing.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/result.h"

namespace pchc::compare {

struct JsonValue {
    enum class Type : std::uint8_t { Null, Bool, Int, Double, String, Array, Object };

    Type type = Type::Null;
    bool boolean = false;
    std::int64_t integer = 0;  // Numbers without fraction or exponent that fit in 64 bits.
    double real = 0;           // Every other number (an Int is also readable through `asDouble`).
    std::string text;          // UTF-8.
    std::vector<JsonValue> items;
    std::vector<std::pair<std::string, JsonValue>> members;  // Document order; first duplicate wins on lookup.

    bool isNull() const noexcept { return type == Type::Null; }
    bool isBool() const noexcept { return type == Type::Bool; }
    bool isInt() const noexcept { return type == Type::Int; }
    bool isNumber() const noexcept { return type == Type::Int || type == Type::Double; }
    bool isString() const noexcept { return type == Type::String; }
    bool isArray() const noexcept { return type == Type::Array; }
    bool isObject() const noexcept { return type == Type::Object; }

    double asDouble() const noexcept { return type == Type::Int ? static_cast<double>(integer) : real; }

    // Member of an object, or nullptr (also for non-objects).
    const JsonValue* find(std::string_view key) const noexcept;
};

inline constexpr int kMaxJsonDepth = 64;

// Parses a whole document. A leading UTF-8 byte-order mark is skipped. Invalid syntax, invalid
// UTF-8, bad escapes, trailing garbage, numbers outside the double range and nesting deeper
// than `kMaxJsonDepth` are errors; the message names the line and column.
Result<JsonValue> parseJson(std::string_view document);

}  // namespace pchc::compare
