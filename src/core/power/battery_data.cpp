#include "core/power/battery_data.h"

#include <cstring>

#include "core/text.h"

namespace pchc::power {
namespace {

std::uint32_t u32(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | static_cast<std::uint32_t>(b[at + 1]) << 8 |
           static_cast<std::uint32_t>(b[at + 2]) << 16 | static_cast<std::uint32_t>(b[at + 3]) << 24;
}

constexpr std::uint32_t kUnknownCapacity = 0xFFFFFFFFu;
constexpr std::uint32_t kUnknownVoltage = 0xFFFFFFFFu;
constexpr std::uint32_t kUnknownRate = 0x80000000u;

}  // namespace

std::wstring chemistryName(const char (&code)[4]) {
    // Microsoft documents these four-character codes for BATTERY_INFORMATION.Chemistry.
    struct Entry {
        const char* code;
        const wchar_t* name;
    };
    static constexpr Entry kNames[] = {{"PbAc", L"Lead acid"},    {"LION", L"Lithium-ion"},       {"Li-I", L"Lithium-ion"},
                                       {"NiCd", L"Nickel-cadmium"}, {"NiMH", L"Nickel-metal hydride"}, {"NiZn", L"Nickel-zinc"},
                                       {"RAM ", L"Rechargeable alkaline-manganese"}};
    for (const Entry& e : kNames)
        if (std::memcmp(code, e.code, 4) == 0) return e.name;
    std::wstring raw;
    for (char c : code)
        if (c >= 0x20 && c < 0x7F) raw.push_back(static_cast<wchar_t>(c));
    return std::wstring(trim(raw));
}

Result<BatteryInformation> parseBatteryInformation(std::span<const std::uint8_t> reply) {
    constexpr std::size_t kSize = 36;
    if (reply.size() < kSize)
        return Result<BatteryInformation>::fail(L"The battery information reply is too short (" + std::to_wstring(reply.size()) +
                                                L" bytes, expected " + std::to_wstring(kSize) + L")");
    BatteryInformation info;
    info.capabilities = u32(reply, 0);
    info.rechargeable = reply[4] == 1;
    char code[4];
    std::memcpy(code, reply.data() + 8, 4);
    info.chemistry = chemistryName(code);
    info.designedCapacity = u32(reply, 12);
    info.fullChargedCapacity = u32(reply, 16);
    info.cycleCount = u32(reply, 32);
    return info;
}

Result<BatteryStatus> parseBatteryStatus(std::span<const std::uint8_t> reply) {
    constexpr std::size_t kSize = 16;
    if (reply.size() < kSize)
        return Result<BatteryStatus>::fail(L"The battery status reply is too short (" + std::to_wstring(reply.size()) +
                                           L" bytes, expected " + std::to_wstring(kSize) + L")");
    BatteryStatus s;
    s.powerState = u32(reply, 0);
    if (const auto v = u32(reply, 4); v != kUnknownCapacity) s.capacityMwh = v;
    if (const auto v = u32(reply, 8); v != kUnknownVoltage) s.voltageMv = v;
    if (const auto v = u32(reply, 12); v != kUnknownRate) s.rateMw = static_cast<std::int32_t>(v);
    return s;
}

Result<ManufactureDate> parseManufactureDate(std::span<const std::uint8_t> reply) {
    if (reply.size() < 4) return Result<ManufactureDate>::fail(L"The manufacture date reply is too short");
    ManufactureDate d;
    d.day = reply[0];
    d.month = reply[1];
    d.year = reply[2] | reply[3] << 8;
    if (d.year < 1995 || d.year > 2100 || d.month < 1 || d.month > 12 || d.day < 1 || d.day > 31)
        return Result<ManufactureDate>::fail(L"The battery reports no valid manufacture date");
    return d;
}

Result<std::wstring> parseBatteryText(std::span<const std::uint8_t> reply) {
    std::wstring text = utf16leToWide(reply.first(reply.size() & ~std::size_t{1}));
    const std::size_t nul = text.find(L'\0');
    if (nul != std::wstring::npos) text.resize(nul);
    const std::wstring_view trimmed = trim(text);
    if (trimmed.empty()) return Result<std::wstring>::fail(L"The battery reports no value");
    return std::wstring(trimmed);
}

}  // namespace pchc::power
