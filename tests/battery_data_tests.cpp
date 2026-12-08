#include <cstring>
#include <vector>

#include "core/power/battery_data.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::power;

namespace {

void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
}

std::vector<std::uint8_t> information(std::uint32_t caps, std::uint8_t tech, const char* chem, std::uint32_t design,
                                      std::uint32_t full, std::uint32_t cycles) {
    std::vector<std::uint8_t> b(36, 0);
    put32(b, 0, caps);
    b[4] = tech;
    std::memcpy(&b[8], chem, 4);
    put32(b, 12, design);
    put32(b, 16, full);
    put32(b, 32, cycles);
    return b;
}

std::vector<std::uint8_t> status(std::uint32_t state, std::uint32_t cap, std::uint32_t mv, std::uint32_t rate) {
    std::vector<std::uint8_t> b(16, 0);
    put32(b, 0, state);
    put32(b, 4, cap);
    put32(b, 8, mv);
    put32(b, 12, rate);
    return b;
}

std::vector<std::uint8_t> utf16(const std::wstring& s, bool nul) {
    std::vector<std::uint8_t> b;
    for (wchar_t c : s) {
        b.push_back(static_cast<std::uint8_t>(c & 0xFF));
        b.push_back(static_cast<std::uint8_t>(c >> 8));
    }
    if (nul) b.insert(b.end(), {0, 0});
    return b;
}

}  // namespace

TEST_CASE("battery: BATTERY_INFORMATION fields are read at their documented offsets") {
    const auto r = parseBatteryInformation(information(kBatterySystemBattery, 1, "LION", 50000, 41000, 312));
    CHECK(r.ok());
    if (!r) return;
    CHECK(r->rechargeable && r->chemistry == L"Lithium-ion" && !r->relativeCapacity());
    CHECK(r->designedCapacity == 50000 && r->fullChargedCapacity == 41000 && r->cycleCount == 312);
}

TEST_CASE("battery: relative capacity is flagged, unknown chemistry keeps its characters") {
    const auto r = parseBatteryInformation(information(kBatterySystemBattery | kBatteryCapacityRelative, 1, "ZnAg", 100, 90, 0));
    CHECK(r.ok() && r->relativeCapacity() && r->chemistry == L"ZnAg");
    const auto blank = parseBatteryInformation(information(0, 0, "\0\0\0\0", 1, 1, 0));
    CHECK(blank.ok() && blank->chemistry.empty() && !blank->rechargeable);
}

TEST_CASE("battery: a truncated information reply fails with the sizes") {
    for (std::size_t n : {std::size_t{0}, std::size_t{4}, std::size_t{35}}) {
        const auto r = parseBatteryInformation(std::vector<std::uint8_t>(n, 0));
        CHECK(!r.ok() && r.error().find(L"too short") != std::wstring::npos);
    }
}

TEST_CASE("battery: BATTERY_STATUS decodes charge, voltage and a signed rate") {
    const auto charging = parseBatteryStatus(status(kPowerOnLine | kPowerCharging, 30000, 12500, 15000));
    CHECK(charging.ok() && *charging->capacityMwh == 30000 && *charging->voltageMv == 12500 && *charging->rateMw == 15000);
    CHECK((charging->powerState & kPowerCharging) != 0);
    const auto discharging = parseBatteryStatus(status(kPowerDischarging, 30000, 11800, static_cast<std::uint32_t>(-8200)));
    CHECK(discharging.ok() && *discharging->rateMw == -8200);
}

TEST_CASE("battery: the unknown sentinels become missing values, not numbers") {
    const auto r = parseBatteryStatus(status(kPowerOnLine, 0xFFFFFFFFu, 0xFFFFFFFFu, 0x80000000u));
    CHECK(r.ok() && !r->capacityMwh && !r->voltageMv && !r->rateMw);
    CHECK(!parseBatteryStatus(std::vector<std::uint8_t>(15, 0)).ok());
}

TEST_CASE("battery: manufacture dates are validated, zeros are not a date") {
    const auto ok = parseManufactureDate(std::vector<std::uint8_t>{14, 3, 0xE7, 0x07});  // 2023-03-14
    CHECK(ok.ok() && ok->year == 2023 && ok->month == 3 && ok->day == 14);
    CHECK(!parseManufactureDate(std::vector<std::uint8_t>{0, 0, 0, 0}).ok());
    CHECK(!parseManufactureDate(std::vector<std::uint8_t>{1, 13, 0xE7, 0x07}).ok());
    CHECK(!parseManufactureDate(std::vector<std::uint8_t>{1, 1, 0x00, 0x00}).ok());
    CHECK(!parseManufactureDate(std::vector<std::uint8_t>{1, 1}).ok());
}

TEST_CASE("battery: text replies are UTF-16, cut at the first NUL and trimmed") {
    CHECK(*parseBatteryText(utf16(L"DELL 4GVMP", true)) == L"DELL 4GVMP");
    CHECK(*parseBatteryText(utf16(L"SMP  ", false)) == L"SMP");
    auto padded = utf16(L"ABC", true);
    padded.insert(padded.end(), {'X', 0, 'Y', 0});
    CHECK(*parseBatteryText(padded) == L"ABC");
    CHECK(!parseBatteryText(utf16(L"", true)).ok());
    CHECK(!parseBatteryText({}).ok());
    CHECK(parseBatteryText(std::vector<std::uint8_t>{'A', 0, 'B'}).ok());  // A stray odd byte is ignored.
}
