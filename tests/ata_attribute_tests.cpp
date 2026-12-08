#include "core/storage/ata_attributes.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::storage;

namespace {

AtaAttributeValue attr(std::uint8_t id, std::uint8_t cur, std::uint64_t raw, std::uint16_t flags = 0x0032) {
    AtaAttributeValue a;
    a.id = id;
    a.flags = flags;
    a.current = cur;
    a.worst = cur;
    for (std::size_t i = 0; i < 6; ++i) a.raw[i] = static_cast<std::uint8_t>(raw >> (8 * i));
    return a;
}

AtaSmartData table(std::initializer_list<AtaAttributeValue> attrs) {
    AtaSmartData d;
    d.attributes = attrs;
    return d;
}

const AtaAttributeRow* row(const AtaDecoded& d, std::uint8_t id) {
    for (const auto& r : d.rows)
        if (r.id == id) return &r;
    return nullptr;
}

}  // namespace

TEST_CASE("ATA vendor from model") {
    CHECK(ataVendorFromModel(L"Samsung SSD 870 EVO 1TB") == AtaVendor::Samsung);
    CHECK(ataVendorFromModel(L"INTEL SSDSC2KW256G8") == AtaVendor::Intel);
    CHECK(ataVendorFromModel(L"CT500MX500SSD1") == AtaVendor::CrucialMicron);
    CHECK(ataVendorFromModel(L"Crucial_CT275MX300SSD1") == AtaVendor::CrucialMicron);
    CHECK(ataVendorFromModel(L"KINGSTON SA400S37240G") == AtaVendor::Kingston);
    CHECK(ataVendorFromModel(L"SanDisk SDSSDA240G") == AtaVendor::SanDisk);
    CHECK(ataVendorFromModel(L"ST4000DM004-2CV104") == AtaVendor::Seagate);
    CHECK(ataVendorFromModel(L"WDC WD40EFRX-68N32N0") == AtaVendor::WesternDigital);
    CHECK(ataVendorFromModel(L"STORAGE DEVICE") == AtaVendor::Unknown);  // "ST" but no digit.
    CHECK(ataVendorFromModel(L"CTRL") == AtaVendor::Unknown);
    CHECK(ataVendorFromModel(L"") == AtaVendor::Unknown);
}

TEST_CASE("ATA counters: raw48 while it fits 32 bits, otherwise not interpreted") {
    const auto d = decodeAtaAttributes(
        table({attr(5, 100, 24), attr(187, 100, 0), attr(197, 100, 2), attr(198, 100, 0), attr(199, 200, 0x0001'0000'0000ull)}),
        nullptr, AtaVendor::Unknown);
    CHECK(d.reallocated && d.reallocated->value() == 24u);
    CHECK(row(d, 5)->decoded == L"24 sectors");
    CHECK(d.reportedUncorrectable->value() == 0u);
    CHECK(d.pending->value() == 2u && d.offlineUncorrectable->value() == 0u);
    CHECK(d.crcErrors && !d.crcErrors->ok());
    CHECK(d.crcErrors->error() == L"Raw value 0x000100000000 uses a vendor-specific encoding and is not interpreted");
    CHECK(row(d, 199)->decoded.empty());
    CHECK(row(d, 199)->raw == 0x0001'0000'0000ull);
    CHECK(!d.powerOnHours && !d.temperatureC && !d.life);  // Absent attributes stay absent.
}

TEST_CASE("ATA power-on hours and cycles use the low 32 bits (Seagate packs more above)") {
    const auto d = decodeAtaAttributes(table({attr(9, 61, 0x1A2B'0000'7105ull), attr(12, 100, 1)}), nullptr,
                                       AtaVendor::Seagate);
    CHECK(d.powerOnHours == std::uint64_t{0x7105});
    CHECK(d.powerCycles == std::uint64_t{1});
    CHECK(row(d, 12)->decoded == L"1 cycle");
}

TEST_CASE("ATA temperature: 194 byte 0, 190 as fallback, implausible values rejected") {
    auto d = decodeAtaAttributes(table({attr(194, 118, 0x002D'001C'0021ull)}), nullptr, AtaVendor::Unknown);
    CHECK(d.temperatureC && d.temperatureC->value() == 33);
    CHECK(row(d, 194)->decoded == L"33 \u00b0C");
    d = decodeAtaAttributes(table({attr(194, 100, 0), attr(190, 60, 40)}), nullptr, AtaVendor::Unknown);
    CHECK(d.temperatureC->value() == 40);
    d = decodeAtaAttributes(table({attr(194, 100, 200)}), nullptr, AtaVendor::Unknown);
    CHECK(d.temperatureC && !d.temperatureC->ok());
    d = decodeAtaAttributes(table({attr(194, 100, 35), attr(190, 65, 36)}), nullptr, AtaVendor::Unknown);
    CHECK(d.temperatureC->value() == 35);  // 194 wins when valid.
}

TEST_CASE("ATA SSD life only for vendors that document it") {
    auto d = decodeAtaAttributes(table({attr(177, 93, 120)}), nullptr, AtaVendor::Samsung);
    CHECK(d.life && d.life->attributeId == 177 && d.life->remainingPct == 93);
    CHECK(row(d, 177)->name == L"Wear Leveling Count");
    d = decodeAtaAttributes(table({attr(233, 15, 0)}), nullptr, AtaVendor::Intel);
    CHECK(d.life && d.life->remainingPct == 15);
    d = decodeAtaAttributes(table({attr(202, 88, 12)}), nullptr, AtaVendor::CrucialMicron);
    CHECK(d.life && d.life->remainingPct == 88);
    d = decodeAtaAttributes(table({attr(231, 97, 0)}), nullptr, AtaVendor::Kingston);
    CHECK(d.life && d.life->remainingPct == 97);
    // SanDisk's 233 is "NAND GB written", not wear: must not be read as life.
    d = decodeAtaAttributes(table({attr(233, 100, 5000)}), nullptr, AtaVendor::SanDisk);
    CHECK(!d.life);
    CHECK(row(d, 233)->name == L"Vendor-specific attribute" && row(d, 233)->decoded.empty());
    d = decodeAtaAttributes(table({attr(177, 93, 0)}), nullptr, AtaVendor::Unknown);
    CHECK(!d.life);
    d = decodeAtaAttributes(table({attr(177, 0xFE, 0)}), nullptr, AtaVendor::Samsung);  // Invalid normalized value.
    CHECK(!d.life);
}

TEST_CASE("ATA host writes/reads use documented units only") {
    auto d = decodeAtaAttributes(table({attr(241, 99, 19'531'250'000ull), attr(242, 99, 1'953'125'000ull)}), nullptr,
                                 AtaVendor::Samsung);
    CHECK(d.hostWrittenGb == 10000.0 && d.hostReadGb == 1000.0);
    CHECK(row(d, 241)->decoded == L"10000.00 GB");
    d = decodeAtaAttributes(table({attr(241, 100, 1000)}), nullptr, AtaVendor::Intel);  // 32 MiB units.
    CHECK(d.hostWrittenGb == 33.55);
    d = decodeAtaAttributes(table({attr(241, 100, 1000)}), nullptr, AtaVendor::Kingston);  // GiB.
    CHECK(d.hostWrittenGb == 1073.74);
    d = decodeAtaAttributes(table({attr(241, 100, 1000)}), nullptr, AtaVendor::Unknown);
    CHECK(!d.hostWrittenGb && row(d, 241)->decoded.empty());
}

TEST_CASE("ATA failing attributes: current at or below a non-zero threshold") {
    const std::vector<AtaThreshold> th{{5, 140}, {9, 0}, {1, 51}, {3, 21}};
    const auto d = decodeAtaAttributes(
        table({attr(5, 100, 600, 0x0033), attr(9, 0x01, 1), attr(1, 200, 0), attr(3, 0xFF, 0)}), &th,
        AtaVendor::Unknown);
    CHECK(row(d, 5)->threshold == std::uint8_t{140} && row(d, 5)->failingNow && row(d, 5)->preFailure);
    CHECK(!row(d, 9)->failingNow);  // Threshold 0 = always passing.
    CHECK(!row(d, 1)->failingNow);
    CHECK(!row(d, 3)->failingNow);  // 0xFF is not a valid normalized value.
    CHECK(d.failing.size() == 1 && d.failing[0] == L"5 Reallocated Sectors Count");

    const auto noThresholds = decodeAtaAttributes(table({attr(5, 100, 0)}), nullptr, AtaVendor::Unknown);
    CHECK(!row(noThresholds, 5)->threshold && noThresholds.failing.empty());
}
