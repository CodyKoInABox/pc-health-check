#include <string>
#include <vector>

#include "core/storage/descriptors.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::storage;
using Bytes = std::vector<std::uint8_t>;

namespace {

void put32(Bytes& b, std::size_t off, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.at(off + static_cast<std::size_t>(i)) = static_cast<std::uint8_t>(v >> (8 * i));
}

// Descriptor followed by its strings, as storport fills it.
Bytes deviceDescriptor(const char* vendor, const char* product, const char* rev, const char* serial,
                       std::uint32_t bus) {
    Bytes b(36, 0);
    auto addString = [&](std::size_t field, const char* s) {
        if (!s) return;
        put32(b, field, static_cast<std::uint32_t>(b.size()));
        b.insert(b.end(), s, s + std::char_traits<char>::length(s));
        b.push_back(0);
    };
    b[8] = 0x00;  // Direct-access device
    b[10] = 0;
    addString(12, vendor);
    addString(16, product);
    addString(20, rev);
    addString(24, serial);
    put32(b, 28, bus);
    put32(b, 0, 1);
    put32(b, 4, static_cast<std::uint32_t>(b.size()));
    return b;
}

}  // namespace

TEST_CASE("device descriptor: strings at their offsets, trimmed") {
    const Bytes b = deviceDescriptor(nullptr, "Samsung SSD 980 1TB     ", "3B4QFXO7", "  0025_38B1_1234 ", 17);
    const auto d = parseDeviceDescriptor(b);
    CHECK(d.ok());
    if (!d) return;
    CHECK(!d->vendorId.has_value());
    CHECK(d->productId == L"Samsung SSD 980 1TB");
    CHECK(d->productRevision == L"3B4QFXO7");
    CHECK(d->serialNumber == L"0025_38B1_1234");
    CHECK(d->busType == 17 && busTypeName(d->busType) == L"NVMe");
    CHECK(!d->removableMedia);
}

TEST_CASE("device descriptor: hostile offsets never read outside the buffer") {
    Bytes b = deviceDescriptor("ATA", "WDC WD40EFRX", "82.00A82", "WD-1234", 11);
    put32(b, 12, 0xFFFF'FFFFu);   // "no string" marker
    put32(b, 16, 10'000);          // Past the end
    put32(b, 24, static_cast<std::uint32_t>(b.size() - 1));  // Points at the final NUL: blank
    const auto d = parseDeviceDescriptor(b);
    CHECK(d.ok());
    CHECK(!d->vendorId && !d->productId && !d->serialNumber);
    CHECK(d->productRevision == L"82.00A82");

    // Size field smaller than the strings: strings beyond Size are ignored.
    Bytes s = deviceDescriptor(nullptr, "Model", nullptr, nullptr, 11);
    put32(s, 4, 38);
    CHECK(parseDeviceDescriptor(s)->productId == L"Mo");
    // Unterminated string at the end of the buffer stops at the buffer end.
    Bytes u = deviceDescriptor(nullptr, "Model", nullptr, nullptr, 11);
    u.pop_back();
    put32(u, 4, static_cast<std::uint32_t>(u.size()));
    CHECK(parseDeviceDescriptor(u)->productId == L"Model");
}

TEST_CASE("device descriptor: truncation and invalid size fail") {
    const Bytes b = deviceDescriptor(nullptr, "Model", nullptr, nullptr, 11);
    CHECK(!parseDeviceDescriptor(std::span<const std::uint8_t>(b.data(), 35)).ok());
    Bytes small = b;
    put32(small, 4, 8);
    CHECK(!parseDeviceDescriptor(small).ok());
    CHECK(busTypeName(7) == L"USB" && busTypeName(11) == L"SATA");
    CHECK(busTypeName(0x7F) == L"Unknown (0x7F)");
}

TEST_CASE("protocol data payload: located relative to the protocol-specific data") {
    Bytes b(48 + 512, 0);
    put32(b, 24, 40);   // ProtocolDataOffset: right after STORAGE_PROTOCOL_SPECIFIC_DATA (40 bytes)
    put32(b, 28, 512);  // ProtocolDataLength
    b[48] = 0xAB;
    b[48 + 511] = 0xCD;
    const auto p = protocolDataPayload(b);
    CHECK(p.ok());
    CHECK(p->size() == 512 && (*p)[0] == 0xAB && (*p)[511] == 0xCD);
}

TEST_CASE("protocol data payload: bad lengths and offsets fail") {
    Bytes b(48 + 512, 0);
    put32(b, 24, 40);
    put32(b, 28, 513);  // One byte too long
    CHECK(!protocolDataPayload(b).ok());
    put32(b, 28, 0);
    CHECK(!protocolDataPayload(b).ok());
    put32(b, 24, 0xFFFF'FFF0u);  // Offset overflow
    put32(b, 28, 512);
    CHECK(!protocolDataPayload(b).ok());
    CHECK(!protocolDataPayload(std::span<const std::uint8_t>(b.data(), 31)).ok());
}
