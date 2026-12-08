#include <vector>

#include "core/lifetime/edid.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::lifetime;

namespace {

// A minimal valid EDID 1.4 block: "GSM" (LG), product 0x5B7F, week 23 of 2019, name "LG ULTRAGEAR"
// and a serial descriptor that must never be decoded.
std::vector<std::uint8_t> sampleEdid(int week = 23, int yearOffset = 29) {
    std::vector<std::uint8_t> b(128, 0);
    const std::uint8_t header[8] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};
    for (int i = 0; i < 8; ++i) b[static_cast<std::size_t>(i)] = header[i];
    const unsigned id = (('G' - 'A' + 1) << 10) | (('S' - 'A' + 1) << 5) | ('M' - 'A' + 1);
    b[8] = static_cast<std::uint8_t>(id >> 8);
    b[9] = static_cast<std::uint8_t>(id & 0xFF);
    b[10] = 0x7F;
    b[11] = 0x5B;
    b[16] = static_cast<std::uint8_t>(week);
    b[17] = static_cast<std::uint8_t>(yearOffset);
    b[18] = 1;
    b[19] = 4;
    const char name[] = "LG ULTRAGEAR\n ";
    b[72 + 3] = 0xFC;
    for (int i = 0; i < 13; ++i) b[static_cast<std::size_t>(72 + 5 + i)] = static_cast<std::uint8_t>(name[i]);
    const char serial[] = "SECRET123456\n";
    b[90 + 3] = 0xFF;
    for (int i = 0; i < 13; ++i) b[static_cast<std::size_t>(90 + 5 + i)] = static_cast<std::uint8_t>(serial[i]);
    unsigned sum = 0;
    for (std::size_t i = 0; i < 127; ++i) sum += b[i];
    b[127] = static_cast<std::uint8_t>((256 - sum % 256) % 256);
    return b;
}

void fixChecksum(std::vector<std::uint8_t>& b) {
    unsigned sum = 0;
    for (std::size_t i = 0; i < 127; ++i) sum += b[i];
    b[127] = static_cast<std::uint8_t>((256 - sum % 256) % 256);
}

}  // namespace

TEST_CASE("edid: maker, model name, product code and manufacture week") {
    const auto e = parseEdid(sampleEdid(), 2026);
    CHECK(e.ok());
    if (!e) return;
    CHECK(e->manufacturerId == L"GSM");
    CHECK(e->productCode == 0x5B7F);
    CHECK(e->modelName == L"LG ULTRAGEAR");
    CHECK(e->week == 23);
    CHECK(e->year == 2019);
    CHECK(!e->modelYear);
    CHECK(e->versionMajor == 1 && e->versionMinor == 4);
    CHECK(describeManufactureDate(*e) == L"week 23 of 2019");
}

TEST_CASE("edid: model year, unspecified week and future years") {
    auto b = sampleEdid(0xFF, 31);
    const auto model = parseEdid(b, 2026);
    CHECK(model && model->modelYear && describeManufactureDate(*model) == L"model year 2021");
    b = sampleEdid(0, 30);
    const auto noWeek = parseEdid(b, 2026);
    CHECK(noWeek && noWeek->week == 0 && describeManufactureDate(*noWeek) == L"2020");
    b = sampleEdid(10, 60);  // 2050
    const auto future = parseEdid(b, 2026);
    CHECK(future && future->year == 0 && describeManufactureDate(*future).empty());
}

TEST_CASE("edid: refuses short, damaged and non-EDID data") {
    auto b = sampleEdid();
    CHECK(!parseEdid(std::span(b.data(), 100), 2026));
    b[127] ^= 1;
    CHECK(!parseEdid(b, 2026));  // checksum
    b = sampleEdid();
    b[0] = 1;
    fixChecksum(b);
    CHECK(!parseEdid(b, 2026));  // header
    b = sampleEdid();
    b[8] = 0;
    b[9] = 0;
    fixChecksum(b);
    CHECK(!parseEdid(b, 2026));  // manufacturer letters out of range
    auto noName = sampleEdid();
    noName[72 + 3] = 0x10;  // dummy descriptor
    fixChecksum(noName);
    const auto e = parseEdid(noName, 2026);
    CHECK(e && e->modelName.empty());
}
