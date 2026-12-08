#include "core/lifetime/edid.h"

#include "core/text.h"

namespace pchc::lifetime {

Result<EdidInfo> parseEdid(std::span<const std::uint8_t> b, int maxYear) {
    if (b.size() < 128) return Result<EdidInfo>::fail(L"EDID is shorter than 128 bytes (" + std::to_wstring(b.size()) + L")");
    static constexpr std::uint8_t kHeader[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    for (int i = 0; i < 8; ++i)
        if (b[static_cast<std::size_t>(i)] != kHeader[i]) return Result<EdidInfo>::fail(L"EDID header is not valid");
    unsigned sum = 0;
    for (std::size_t i = 0; i < 128; ++i) sum += b[i];
    if (sum % 256 != 0) return Result<EdidInfo>::fail(L"EDID checksum does not match");

    EdidInfo e;
    const unsigned id = (unsigned{b[8]} << 8) | b[9];
    for (int shift : {10, 5, 0}) {
        const unsigned letter = (id >> shift) & 0x1F;
        if (letter < 1 || letter > 26) return Result<EdidInfo>::fail(L"EDID manufacturer id is not valid");
        e.manufacturerId.push_back(static_cast<wchar_t>(L'A' + letter - 1));
    }
    e.productCode = static_cast<std::uint16_t>(b[10] | (b[11] << 8));
    e.versionMajor = b[18];
    e.versionMinor = b[19];
    const int week = b[16];
    e.year = 1990 + b[17];
    if (week == 0xFF) e.modelYear = true;
    else if (week >= 1 && week <= 54) e.week = week;
    if (e.year > maxYear) e.year = 0;  // A future date is not a date we can report.

    for (std::size_t d = 54; d + 18 <= 126; d += 18) {
        if (b[d] != 0 || b[d + 1] != 0 || b[d + 3] != 0xFC) continue;
        std::wstring name;
        for (std::size_t i = d + 5; i < d + 18 && b[i] != 0x0A; ++i)
            if (b[i] >= 0x20 && b[i] < 0x7F) name.push_back(static_cast<wchar_t>(b[i]));
        e.modelName = std::wstring(trim(name));
    }
    return e;
}

std::wstring describeManufactureDate(const EdidInfo& e) {
    if (e.year == 0) return L"";
    if (e.modelYear) return L"model year " + std::to_wstring(e.year);
    if (e.week > 0) return L"week " + std::to_wstring(e.week) + L" of " + std::to_wstring(e.year);
    return std::to_wstring(e.year);
}

}  // namespace pchc::lifetime
