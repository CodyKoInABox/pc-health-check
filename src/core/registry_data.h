// Decoding of raw registry value data (REG_* payload bytes) into model Values.
// Pure: the Windows registry reader fetches bytes, this turns them into facts, so every
// REG_* edge case (missing NUL terminators, odd lengths, wrong sizes) is unit-tested.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/model.h"
#include "core/result.h"

namespace pchc {

// Numeric values of the Windows REG_* types.
enum RegType : std::uint32_t {
    kRegNone = 0,
    kRegSz = 1,
    kRegExpandSz = 2,
    kRegBinary = 3,
    kRegDword = 4,
    kRegDwordBigEndian = 5,
    kRegLink = 6,
    kRegMultiSz = 7,
    kRegQword = 11,
};

std::wstring_view regTypeName(std::uint32_t type) noexcept;

// REG_SZ / EXPAND_SZ / LINK payload (UTF-16LE, usually but not always NUL terminated).
// EXPAND_SZ is returned unexpanded: expanding would substitute this machine's variables.
std::wstring decodeRegString(std::span<const std::uint8_t> data);
// REG_MULTI_SZ payload: strings separated by NUL, closed by an empty string.
std::vector<std::wstring> decodeRegMultiString(std::span<const std::uint8_t> data);

// Typed decoding: strings -> wstring, DWORD -> int64, QWORD -> int64 (decimal string if it
// does not fit), MULTI_SZ -> "a; b; c", BINARY/NONE -> "AB CD EF" hex bytes.
// Fails (with a reason) on a payload whose size contradicts its type.
Result<Value> decodeRegValue(std::uint32_t type, std::span<const std::uint8_t> data);

}  // namespace pchc
