#include "core/registry_data.h"

#include <limits>

#include "core/text.h"

namespace pchc {

std::wstring_view regTypeName(std::uint32_t type) noexcept {
    switch (type) {
        case kRegNone: return L"REG_NONE";
        case kRegSz: return L"REG_SZ";
        case kRegExpandSz: return L"REG_EXPAND_SZ";
        case kRegBinary: return L"REG_BINARY";
        case kRegDword: return L"REG_DWORD";
        case kRegDwordBigEndian: return L"REG_DWORD_BIG_ENDIAN";
        case kRegLink: return L"REG_LINK";
        case kRegMultiSz: return L"REG_MULTI_SZ";
        case kRegQword: return L"REG_QWORD";
        default: return L"unknown registry type";
    }
}

std::wstring decodeRegString(std::span<const std::uint8_t> data) {
    std::wstring s = utf16leToWide(data);
    const std::size_t nul = s.find(L'\0');
    if (nul != std::wstring::npos) s.resize(nul);
    return s;
}

std::vector<std::wstring> decodeRegMultiString(std::span<const std::uint8_t> data) {
    const std::wstring all = utf16leToWide(data);
    std::vector<std::wstring> out;
    std::size_t start = 0;
    while (start < all.size()) {
        const std::size_t nul = all.find(L'\0', start);
        const std::size_t end = nul == std::wstring::npos ? all.size() : nul;
        if (end == start) break;  // Empty string ends the list.
        out.emplace_back(all, start, end - start);
        start = end + 1;
    }
    return out;
}

Result<Value> decodeRegValue(std::uint32_t type, std::span<const std::uint8_t> d) {
    switch (type) {
        case kRegSz:
        case kRegExpandSz:
        case kRegLink: return Value{decodeRegString(d)};
        case kRegMultiSz: return Value{join(decodeRegMultiString(d), L"; ")};
        case kRegDword:
        case kRegDwordBigEndian: {
            if (d.size() != 4)
                return Result<Value>::fail(std::wstring(regTypeName(type)) + L" has " + std::to_wstring(d.size()) +
                                           L" bytes instead of 4");
            std::uint32_t v;
            if (type == kRegDword) {
                v = static_cast<std::uint32_t>(d[0]) | (static_cast<std::uint32_t>(d[1]) << 8) |
                    (static_cast<std::uint32_t>(d[2]) << 16) | (static_cast<std::uint32_t>(d[3]) << 24);
            } else {
                v = static_cast<std::uint32_t>(d[3]) | (static_cast<std::uint32_t>(d[2]) << 8) |
                    (static_cast<std::uint32_t>(d[1]) << 16) | (static_cast<std::uint32_t>(d[0]) << 24);
            }
            return Value{static_cast<std::int64_t>(v)};
        }
        case kRegQword: {
            if (d.size() != 8)
                return Result<Value>::fail(L"REG_QWORD has " + std::to_wstring(d.size()) + L" bytes instead of 8");
            std::uint64_t v = 0;
            for (int i = 7; i >= 0; --i) v = (v << 8) | d[static_cast<std::size_t>(i)];
            if (v > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
                return Value{std::to_wstring(v)};  // Keep the exact value instead of wrapping negative.
            return Value{static_cast<std::int64_t>(v)};
        }
        case kRegBinary:
        case kRegNone: {
            static constexpr wchar_t kDigits[] = L"0123456789ABCDEF";
            std::wstring out;
            for (std::size_t i = 0; i < d.size(); ++i) {
                if (i) out.push_back(L' ');
                out.push_back(kDigits[d[i] >> 4]);
                out.push_back(kDigits[d[i] & 0xF]);
            }
            return Value{std::move(out)};
        }
        default: return Result<Value>::fail(L"unsupported registry value type " + std::to_wstring(type));
    }
}

}  // namespace pchc
