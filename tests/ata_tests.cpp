#include <vector>

#include "core/storage/ata.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::storage;
using Bytes = std::vector<std::uint8_t>;

namespace {

void putWord(Bytes& b, std::size_t word, std::uint16_t v) {
    b.at(2 * word) = static_cast<std::uint8_t>(v);
    b.at(2 * word + 1) = static_cast<std::uint8_t>(v >> 8);
}

// ATA strings: two characters per word, first character in the high byte.
void putAtaString(Bytes& b, std::size_t word, std::size_t words, const char* text) {
    std::string s(text);
    s.resize(2 * words, ' ');
    for (std::size_t i = 0; i < words; ++i)
        putWord(b, word + i, static_cast<std::uint16_t>((static_cast<unsigned char>(s[2 * i]) << 8) |
                                                        static_cast<unsigned char>(s[2 * i + 1])));
}

void sealChecksum(Bytes& b) {
    unsigned sum = 0;
    for (std::size_t i = 0; i < 511; ++i) sum += b[i];
    b[511] = static_cast<std::uint8_t>(-static_cast<int>(sum & 0xFF) & 0xFF);
}

Bytes sampleIdentify(bool withIntegrityWord = true) {
    Bytes b(512, 0);
    putAtaString(b, 10, 10, "  WD-WCC7K1234567");
    putAtaString(b, 23, 4, "82.00A82");
    putAtaString(b, 27, 20, "WDC WD40EFRX-68N32N0");
    putWord(b, 82, 0x0001);  // SMART supported.
    putWord(b, 83, 0x4000);
    putWord(b, 85, 0x0001);  // SMART enabled.
    putWord(b, 87, 0x4000);
    putWord(b, 217, 5400);
    if (withIntegrityWord) {
        b[510] = 0xA5;
        sealChecksum(b);
    }
    return b;
}

void putAttr(Bytes& b, std::size_t slot, std::uint8_t id, std::uint16_t flags, std::uint8_t cur, std::uint8_t worst,
             std::uint64_t raw) {
    const std::size_t off = 2 + slot * 12;
    b[off] = id;
    b[off + 1] = static_cast<std::uint8_t>(flags);
    b[off + 2] = static_cast<std::uint8_t>(flags >> 8);
    b[off + 3] = cur;
    b[off + 4] = worst;
    for (std::size_t i = 0; i < 6; ++i) b[off + 5 + i] = static_cast<std::uint8_t>(raw >> (8 * i));
}

Bytes sampleSmartData() {
    Bytes b(512, 0);
    b[0] = 0x10;
    putAttr(b, 0, 5, 0x0033, 200, 200, 3);
    putAttr(b, 1, 9, 0x0032, 61, 61, 0x0000'0000'7105ull);
    putAttr(b, 3, 194, 0x0022, 118, 98, 0x0000'2D00'1C00'0021ull & 0xFFFF'FFFF'FFFFull);
    sealChecksum(b);
    return b;
}

}  // namespace

TEST_CASE("ATA: only the four read-only commands exist, with the SMART signature") {
    const AtaTaskFile id = ataTaskFile(AtaReadCommand::Identify);
    CHECK(id.command == 0xEC && id.sectorCount == 1 && id.features == 0);
    for (const auto& [cmd, feature] : {std::pair{AtaReadCommand::SmartReadData, 0xD0},
                                      std::pair{AtaReadCommand::SmartReadThresholds, 0xD1},
                                      std::pair{AtaReadCommand::SmartReturnStatus, 0xDA}}) {
        const AtaTaskFile t = ataTaskFile(cmd);
        CHECK(t.command == 0xB0);
        CHECK(t.features == feature);
        CHECK(t.lbaMid == 0x4F && t.lbaHigh == 0xC2);
    }
    CHECK(!ataCommandReturnsData(AtaReadCommand::SmartReturnStatus));
    CHECK(ataTaskFile(AtaReadCommand::SmartReturnStatus).sectorCount == 0);
}

TEST_CASE("SAT: ATA PASS-THROUGH (16) and (12) CDBs") {
    const auto c = satCdb16(AtaReadCommand::SmartReadData);
    CHECK(c[0] == 0x85 && c[1] == 0x08 && c[2] == 0x0E);  // PIO Data-In, length in sectors.
    CHECK(c[4] == 0xD0 && c[6] == 1 && c[10] == 0x4F && c[12] == 0xC2 && c[14] == 0xB0);
    const auto s = satCdb16(AtaReadCommand::SmartReturnStatus);
    CHECK(s[1] == 0x06 && s[2] == 0x20);  // Non-data with CK_COND.
    CHECK(s[4] == 0xDA && s[6] == 0);
    const auto t = satCdb12(AtaReadCommand::Identify);
    CHECK(t[0] == 0xA1 && t[1] == 0x08 && t[2] == 0x0E && t[4] == 1 && t[9] == 0xEC);
}

TEST_CASE("SAT: registers from descriptor and fixed sense data") {
    Bytes desc(8 + 14, 0);
    desc[0] = 0x72;
    desc[1] = 0x01;  // RECOVERED ERROR
    desc[7] = 14;
    desc[8] = 0x09;
    desc[9] = 12;
    desc[8 + 9] = 0xF4;
    desc[8 + 11] = 0x2C;
    desc[8 + 13] = 0x50;
    const auto r = parseSatSense(desc);
    CHECK(r.ok() && r->lbaMid == 0xF4 && r->lbaHigh == 0x2C && r->status == 0x50);
    CHECK(!decodeSmartReturnStatus(r->lbaMid, r->lbaHigh).value());

    Bytes truncated(desc.begin(), desc.begin() + 15);  // Descriptor cut short.
    CHECK(!parseSatSense(truncated).ok());
    Bytes noAta = desc;
    noAta[8] = 0x02;  // Some other descriptor type.
    CHECK(!parseSatSense(noAta).ok());

    Bytes fixed(18, 0);
    fixed[0] = 0x70;
    fixed[2] = 0x01;
    fixed[4] = 0x50;
    fixed[10] = 0x4F;
    fixed[11] = 0xC2;
    const auto f = parseSatSense(fixed);
    CHECK(f.ok() && decodeSmartReturnStatus(f->lbaMid, f->lbaHigh).value());
    fixed[2] = 0x05;  // ILLEGAL REQUEST: the bridge does not support pass-through.
    CHECK(parseSatSense(fixed).error().find(L"rejected") != std::wstring::npos);
    CHECK(!parseSatSense(Bytes(11, 0x70)).ok());
    CHECK(!parseSatSense({}).ok());
    CHECK(!parseSatSense(Bytes{0x00, 0x00}).ok());
}

TEST_CASE("SAT: sense key of fixed and descriptor sense data") {
    CHECK(senseKey(Bytes{0x70, 0x00, 0x05}) == std::uint8_t{5});
    CHECK(senseKey(Bytes{0xF0, 0x00, 0x25}) == std::uint8_t{5});  // Valid bit set, ILI flag in the key byte.
    CHECK(senseKey(Bytes{0x72, 0x01}) == std::uint8_t{1});
    CHECK(!senseKey(Bytes{0x70, 0x00}));
    CHECK(!senseKey(Bytes{0x7F, 0x00, 0x05}));
    CHECK(!senseKey({}));
}

TEST_CASE("SMART RETURN STATUS decoding") {
    CHECK(decodeSmartReturnStatus(0x4F, 0xC2).value());
    CHECK(!decodeSmartReturnStatus(0xF4, 0x2C).value());
    CHECK(!decodeSmartReturnStatus(0x00, 0x00).ok());  // A bridge that ignored the command.
}

TEST_CASE("IDENTIFY: strings, SMART bits, rotation rate, integrity word") {
    const auto id = parseAtaIdentify(sampleIdentify());
    CHECK(id.ok());
    CHECK(id->model == L"WDC WD40EFRX-68N32N0");
    CHECK(id->serial == L"WD-WCC7K1234567");
    CHECK(id->firmware == L"82.00A82");
    CHECK(id->smartSupported && id->smartEnabled && !id->trimSupported);
    CHECK(id->rotationRate == std::uint16_t{5400});

    Bytes ssd = sampleIdentify(false);  // No integrity word: no checksum to verify.
    putWord(ssd, 217, 1);
    putWord(ssd, 169, 1);
    putWord(ssd, 87, 0x0000);  // Word 85 not valid -> SMART enabled unknown, treated as not enabled.
    const auto s = parseAtaIdentify(ssd);
    CHECK(s.ok() && s->rotationRate == std::uint16_t{1} && s->trimSupported && !s->smartEnabled);
}

TEST_CASE("IDENTIFY: truncation, empty data and bad checksum fail with a reason") {
    const Bytes good = sampleIdentify();
    CHECK(parseAtaIdentify(Bytes(good.begin(), good.begin() + 511)).error().find(L"truncated") != std::wstring::npos);
    CHECK(!parseAtaIdentify({}).ok());
    CHECK(parseAtaIdentify(Bytes(512, 0)).error().find(L"empty") != std::wstring::npos);
    Bytes bad = good;
    bad[100] ^= 0x01;
    CHECK(parseAtaIdentify(bad).error().find(L"checksum") != std::wstring::npos);
    Bytes longer = good;  // Trailing bytes beyond the sector are ignored.
    longer.resize(600, 0xFF);
    CHECK(parseAtaIdentify(longer).ok());
}

TEST_CASE("SMART data: attribute slots, raw48, empty slots skipped") {
    const auto d = parseAtaSmartData(sampleSmartData());
    CHECK(d.ok());
    CHECK(d->revision == 0x10);
    CHECK(d->attributes.size() == 3);
    CHECK(d->attributes[0].id == 5 && d->attributes[0].current == 200 && d->attributes[0].raw48() == 3u);
    CHECK(d->attributes[0].flags == 0x0033);
    CHECK(d->attributes[2].id == 194 && d->attributes[2].worst == 98);
    CHECK(d->attributes[2].raw[0] == 0x21);
}

TEST_CASE("SMART data: truncation, all zeros and bad checksum fail") {
    const Bytes good = sampleSmartData();
    for (std::size_t n : {0u, 1u, 100u, 511u})
        CHECK(parseAtaSmartData(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n))).error().find(
                  L"truncated") != std::wstring::npos);
    CHECK(parseAtaSmartData(Bytes(512, 0)).error().find(L"empty") != std::wstring::npos);
    Bytes bad = good;
    bad[7] ^= 0x10;
    CHECK(parseAtaSmartData(bad).error().find(L"checksum") != std::wstring::npos);
}

TEST_CASE("SMART thresholds: parsed by id, checksum and truncation checked") {
    Bytes b(512, 0);
    b[2] = 5;
    b[3] = 140;
    b[2 + 12] = 9;
    b[2 + 13] = 0;
    sealChecksum(b);
    const auto t = parseAtaSmartThresholds(b);
    CHECK(t.ok() && t->size() == 2);
    CHECK((*t)[0].id == 5 && (*t)[0].threshold == 140 && (*t)[1].id == 9 && (*t)[1].threshold == 0);
    Bytes bad = b;
    bad[3] = 141;
    CHECK(parseAtaSmartThresholds(bad).error().find(L"checksum") != std::wstring::npos);
    CHECK(parseAtaSmartThresholds(Bytes(b.begin(), b.begin() + 300)).error().find(L"truncated") != std::wstring::npos);
}

TEST_CASE("ATA checksum helper") {
    Bytes b(512, 0);
    b[0] = 1;
    CHECK(!ataSectorChecksumOk(b));
    b[511] = 0xFF;
    CHECK(ataSectorChecksumOk(b));
    CHECK(!ataSectorChecksumOk(Bytes(10, 0)));
}
