#include <cstring>

#include "core/smbios.h"
#include "test_support.h"

using namespace pchc;
using Bytes = std::vector<std::uint8_t>;

namespace {

// Builds structures like firmware does: formatted area + string set.
struct Structure {
    std::uint8_t type;
    std::uint16_t handle;
    Bytes formatted;  // Bytes after the 4-byte header.
    std::vector<std::string> strings;
    Structure(std::uint8_t t, std::uint16_t h, std::size_t formattedSize, std::vector<std::string> s = {})
        : type(t), handle(h), formatted(formattedSize, 0), strings(std::move(s)) {}
    // Offsets are SMBIOS offsets (from the structure start, header included).
    Structure& u8(std::size_t off, std::uint8_t v) { formatted.at(off - 4) = v; return *this; }
    Structure& u16(std::size_t off, std::uint16_t v) { u8(off, static_cast<std::uint8_t>(v & 0xFF)); return u8(off + 1, static_cast<std::uint8_t>(v >> 8)); }
    Structure& u32(std::size_t off, std::uint32_t v) { u16(off, v & 0xFFFF); return u16(off + 2, static_cast<std::uint16_t>(v >> 16)); }
    Structure& u64(std::size_t off, std::uint64_t v) { u32(off, static_cast<std::uint32_t>(v)); return u32(off + 4, static_cast<std::uint32_t>(v >> 32)); }
    Bytes bytes() const {
        Bytes out{type, static_cast<std::uint8_t>(4 + formatted.size()), static_cast<std::uint8_t>(handle & 0xFF),
                  static_cast<std::uint8_t>(handle >> 8)};
        out.insert(out.end(), formatted.begin(), formatted.end());
        if (strings.empty()) {
            out.push_back(0);
        } else {
            for (const auto& s : strings) {
                out.insert(out.end(), s.begin(), s.end());
                out.push_back(0);
            }
        }
        out.push_back(0);
        return out;
    }
};

Bytes concat(std::initializer_list<Structure> list) {
    Bytes out;
    for (const auto& s : list) {
        const Bytes b = s.bytes();
        out.insert(out.end(), b.begin(), b.end());
    }
    return out;
}

Bytes rawBlob(const Bytes& table, std::uint8_t major, std::uint8_t minor) {
    Bytes out{0, major, minor, 0, static_cast<std::uint8_t>(table.size()), static_cast<std::uint8_t>(table.size() >> 8),
              static_cast<std::uint8_t>(table.size() >> 16), static_cast<std::uint8_t>(table.size() >> 24)};
    out.insert(out.end(), table.begin(), table.end());
    return out;
}

Structure memoryDevice(std::uint16_t handle, std::uint16_t rawSize, const char* locator) {
    Structure s(17, handle, 0x5C - 4, {locator, "BANK 0", "Corsair", "00000000", "Unknown", "CMK32GX4M2D3200C16"});
    s.u16(0x04, 0x1000).u16(0x08, 64).u16(0x0A, 64).u16(0x0C, rawSize).u8(0x0E, 0x09);
    s.u8(0x10, 1).u8(0x11, 2).u8(0x12, 0x1A).u16(0x13, 0x80).u16(0x15, 3200);
    s.u8(0x17, 3).u8(0x18, 4).u8(0x19, 5).u8(0x1A, 6).u8(0x1B, 0x02);
    s.u16(0x20, 3200).u16(0x22, 1200).u16(0x24, 1350).u16(0x26, 1350);
    return s;
}

Bytes sampleTable() {
    Structure biosFull(0, 0x0000, 0x1A - 4, {"American Megatrends International, LLC.", "F15", "08/16/2022"});
    biosFull.u8(4, 1).u8(5, 2).u8(8, 3).u8(9, 0xFF).u8(0x14, 5).u8(0x15, 17).u8(0x16, 0xFF).u8(0x17, 0xFF).u16(0x18, 0x0010);

    Structure system(1, 0x0001, 0x1B - 4,
                     {"Gigabyte Technology Co., Ltd.", "B550 AORUS ELITE", "-CF", "To Be Filled By O.E.M.", "Default string", "B550 MB"});
    system.u8(4, 1).u8(5, 2).u8(6, 3).u8(7, 4).u8(0x19, 5).u8(0x1A, 6);
    const std::uint8_t uuid[16] = {0x78, 0x56, 0x34, 0x12, 0xBC, 0x9A, 0xF0, 0xDE, 0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};
    for (int i = 0; i < 16; ++i) system.u8(8 + static_cast<std::size_t>(i), uuid[i]);

    Structure board(2, 0x0002, 0x0F - 4, {"Gigabyte Technology Co., Ltd.", "B550 AORUS ELITE", "Default string", "Default string"});
    board.u8(4, 1).u8(5, 2).u8(6, 3).u8(7, 4);
    Structure chassis(3, 0x0003, 0x15 - 4, {"Default string"});
    chassis.u8(4, 1).u8(5, 0x80 | 0x07);  // Locked tower.

    Structure cpu(4, 0x0004, 0x30 - 4,
                  {"AM4", "Advanced Micro Devices, Inc.", "AMD Ryzen 7 5800X 8-Core Processor"});
    cpu.u8(4, 1).u8(5, 3).u8(7, 2).u8(0x10, 3).u16(0x12, 100).u16(0x14, 4700).u16(0x16, 3800).u8(0x18, 0x41);
    cpu.u8(0x23, 8).u8(0x24, 8).u8(0x25, 16);
    Structure bigCpu(4, 0x0005, 0x30 - 4, {"SP3", "AMD", "EPYC"});
    bigCpu.u8(4, 1).u8(7, 2).u8(0x10, 3).u8(0x18, 0x41).u8(0x23, 0xFF).u8(0x24, 0xFF).u8(0x25, 0xFF);
    bigCpu.u16(0x2A, 256).u16(0x2C, 128).u16(0x2E, 512);

    Structure array(16, 0x1000, 0x17 - 4);
    array.u8(4, 3).u8(5, 3).u8(6, 3).u32(7, 0x80000000u).u16(0x0D, 4).u64(0x0F, 128ull * 1024 * 1024 * 1024);

    Structure dev0 = memoryDevice(0x1100, 16384, "DIMM_A1");
    Structure empty = memoryDevice(0x1101, 0, "DIMM_A2");
    Structure ext = memoryDevice(0x1102, 0x7FFF, "DIMM_B1");
    ext.u32(0x1C, 32768).u8(0x12, 0x22).u16(0x15, 0xFFFF).u32(0x54, 6400).u16(0x20, 0xFFFF).u32(0x58, 6000);
    Structure kb = memoryDevice(0x1103, 0x8000 | 512, "DIMM_B2");
    Structure unknownSize = memoryDevice(0x1104, 0xFFFF, "DIMM_C1");
    Structure end(127, 0x7F00, 0);
    return concat({biosFull, system, board, chassis, cpu, bigCpu, array, dev0, empty, ext, kb, unknownSize, end});
}

}  // namespace

TEST_CASE("parses a complete table and finds every structure") {
    const Bytes table = sampleTable();
    const auto parsed = parseRawSmbiosData(rawBlob(table, 3, 3));
    CHECK(parsed.has_value());
    if (!parsed) return;
    CHECK(!parsed->truncated && parsed->parseNote.empty());
    CHECK(parsed->majorVersion == 3 && parsed->minorVersion == 3 && parsed->versionAtLeast(2, 6));
    CHECK(parsed->structures.size() == 13);
    CHECK(parsed->structures.back().type == 127);
    CHECK(parsed->ofType(17).size() == 5 && parsed->ofType(4).size() == 2 && parsed->ofType(99).empty());
}

TEST_CASE("BIOS: strings, extended ROM size and release versions") {
    const auto t = parseRawSmbiosData(rawBlob(sampleTable(), 3, 3));
    const auto bios = decodeBios(*t->ofType(0).front());
    CHECK(bios && bios->vendor == L"American Megatrends International, LLC." && bios->version == L"F15");
    CHECK(bios && bios->releaseDate == L"08/16/2022");
    CHECK(bios && bios->romSizeBytes == 16ull * 1024 * 1024);
    CHECK(bios && bios->biosMajor == 5 && bios->biosMinor == 17);
    CHECK(bios && !bios->ecMajor && !bios->ecMinor);  // 0xFF means "not available".
    const auto date = parseBiosReleaseDate(*bios->releaseDate);
    CHECK(date && date->year == 2022 && date->month == 8 && date->day == 16);
}

TEST_CASE("System: UUID byte order depends on SMBIOS version, placeholders are detectable") {
    const auto t = parseRawSmbiosData(rawBlob(sampleTable(), 3, 3));
    const auto sys = decodeSystem(*t->ofType(1).front(), *t);
    CHECK(sys && sys->uuid == L"12345678-9ABC-DEF0-0123-456789ABCDEF");
    CHECK(sys && sys->manufacturer == L"Gigabyte Technology Co., Ltd." && sys->sku == L"Default string");
    CHECK(sys && sys->serial && isOemPlaceholder(*sys->serial));
    CHECK(sys && sys->product && !isOemPlaceholder(*sys->product));
    CHECK(sys && sys->family == L"B550 MB");
    SmbiosTable legacy = *t;
    legacy.majorVersion = 2, legacy.minorVersion = 4;  // Pre-2.6 stores the UUID big endian.
    CHECK(decodeSystem(*t->ofType(1).front(), legacy)->uuid == L"78563412-BC9A-F0DE-0123-456789ABCDEF");
}

TEST_CASE("System: all-zero or all-FF UUID means not set") {
    Structure s(1, 1, 0x1B - 4);
    for (int i = 0; i < 16; ++i) s.u8(8 + static_cast<std::size_t>(i), 0xFF);
    SmbiosTable t = parseSmbiosStructures(concat({s}), 3, 0);
    CHECK(!decodeSystem(t.structures[0], t)->uuid);
    for (int i = 0; i < 16; ++i) s.u8(8 + static_cast<std::size_t>(i), 0);
    t = parseSmbiosStructures(concat({s}), 3, 0);
    CHECK(!decodeSystem(t.structures[0], t)->uuid);
}

TEST_CASE("Baseboard and chassis") {
    const auto t = parseRawSmbiosData(rawBlob(sampleTable(), 3, 3));
    const auto board = decodeBaseboard(*t->ofType(2).front());
    CHECK(board && board->product == L"B550 AORUS ELITE" && board->version == L"Default string");
    CHECK(board && !board->assetTag);  // String number 0 = no string.
    const auto chassis = decodeChassis(*t->ofType(3).front());
    CHECK(chassis && chassis->typeName == L"Tower");  // Lock bit stripped.
}

TEST_CASE("Processor: counts, speeds, 16-bit extended counts, populated flag") {
    const auto t = parseRawSmbiosData(rawBlob(sampleTable(), 3, 3));
    const auto cpus = processors(*t);
    CHECK(cpus.size() == 2);
    CHECK(cpus[0].version == L"AMD Ryzen 7 5800X 8-Core Processor" && cpus[0].socket == L"AM4");
    CHECK(cpus[0].cores == 8u && cpus[0].enabledCores == 8u && cpus[0].threads == 16u);
    CHECK(cpus[0].maxSpeedMHz == 4700u && cpus[0].currentSpeedMHz == 3800u && cpus[0].externalClockMHz == 100u);
    CHECK(cpus[0].socketPopulated && cpus[0].status == L"Enabled");
    CHECK(cpus[1].cores == 256u && cpus[1].enabledCores == 128u && cpus[1].threads == 512u);
    CHECK(!cpus[1].maxSpeedMHz && !cpus[1].currentSpeedMHz);  // 0 = unknown, not "0 MHz".
}

TEST_CASE("Memory array: extended capacity") {
    const auto t = parseRawSmbiosData(rawBlob(sampleTable(), 3, 3));
    const auto arrays = memoryArrays(*t);
    CHECK(arrays.size() == 1 && arrays[0].handle == 0x1000);
    CHECK(arrays[0].maxCapacityBytes == 128ull * 1024 * 1024 * 1024);
    CHECK(arrays[0].deviceSlots == 4 && arrays[0].location == L"System board" && arrays[0].errorCorrection == L"None");
}

TEST_CASE("Memory devices: size encodings, speeds, populated state") {
    const auto t = parseRawSmbiosData(rawBlob(sampleTable(), 3, 3));
    const auto d = memoryDevices(*t);
    CHECK(d.size() == 5);
    CHECK(d[0].populated == true && d[0].sizeBytes == 16384ull * 1024 * 1024);
    CHECK(d[0].memoryType == L"DDR4" && d[0].formFactor == L"DIMM");
    CHECK(d[0].speedMTs == 3200u && d[0].configuredSpeedMTs == 3200u);
    CHECK(d[0].minVoltageMv == 1200 && d[0].maxVoltageMv == 1350 && d[0].configuredVoltageMv == 1350);
    CHECK(d[0].rank == 2 && d[0].ecc == false);
    CHECK(d[0].deviceLocator == L"DIMM_A1" && d[0].partNumber == L"CMK32GX4M2D3200C16");
    CHECK(d[0].manufacturer == L"Corsair" && d[0].serial && isOemPlaceholder(*d[0].serial));
    CHECK(d[0].assetTag && isOemPlaceholder(*d[0].assetTag));  // "Unknown".

    CHECK(d[1].populated == false && d[1].sizeBytes == 0 && !d[1].ecc);  // Empty slot.
    CHECK(d[2].sizeBytes == 32768ull * 1024 * 1024 && d[2].memoryType == L"DDR5");
    CHECK(d[2].speedMTs == 6400u && d[2].configuredSpeedMTs == 6000u);  // Extended speed fields.
    CHECK(d[3].sizeBytes == 512ull * 1024);                           // KB granularity bit.
    CHECK(!d[4].populated && !d[4].sizeBytes);                        // 0xFFFF: unknown, not "empty".
}

TEST_CASE("Memory devices: ECC detected from widths, unknown widths stay unknown") {
    Structure ecc = memoryDevice(1, 8192, "A");
    ecc.u16(0x08, 72).u16(0x0A, 64);
    Structure unk = memoryDevice(2, 8192, "B");
    unk.u16(0x08, 0xFFFF).u16(0x0A, 0xFFFF);
    const SmbiosTable t = parseSmbiosStructures(concat({ecc, unk}), 3, 3);
    const auto d = memoryDevices(t);
    CHECK(d[0].ecc == true && d[0].totalWidthBits == 72);
    CHECK(!d[1].ecc && !d[1].totalWidthBits && !d[1].dataWidthBits);
}

TEST_CASE("unknown enumerations are labelled, never blank or guessed") {
    Structure s = memoryDevice(1, 4096, "A");
    s.u8(0x12, 0x77).u8(0x0E, 0x66);
    const SmbiosTable t = parseSmbiosStructures(concat({s}), 3, 3);
    const auto d = memoryDevices(t);
    CHECK(d[0].memoryType == L"Unknown (0x77)" && d[0].formFactor == L"Unknown (0x66)");
}

TEST_CASE("short (old SMBIOS 2.1) memory device: later fields are absent, not zero") {
    Structure s(17, 7, 0x15 - 4, {"SLOT 1"});
    s.u16(0x0C, 1024).u8(0x10, 1).u8(0x12, 0x03);
    const SmbiosTable t = parseSmbiosStructures(concat({s}), 2, 1);
    const auto d = memoryDevices(t);
    CHECK(d.size() == 1 && d[0].sizeBytes == 1024ull * 1024 * 1024);
    CHECK(!d[0].speedMTs && !d[0].configuredSpeedMTs && !d[0].minVoltageMv && !d[0].rank);
    CHECK(d[0].memoryType == L"DRAM");
}

TEST_CASE("structures too short to decode are skipped") {
    Structure tiny(17, 1, 0x08 - 4);
    const SmbiosTable t = parseSmbiosStructures(concat({tiny}), 3, 0);
    CHECK(t.structures.size() == 1 && memoryDevices(t).empty());
}

TEST_CASE("string sanitising: control characters, blank strings, bad indexes, non-ASCII") {
    Structure s(2, 1, 0x0F - 4, {"Vendor\tX\x01", "   ", "Caf\xC3\xA9"});
    s.u8(4, 1).u8(5, 2).u8(6, 3).u8(7, 9).u8(8, 0);
    const SmbiosTable t = parseSmbiosStructures(concat({s}), 3, 0);
    const auto b = decodeBaseboard(t.structures[0]);
    CHECK(b && b->manufacturer == L"Vendor X");     // Control chars -> space, trimmed.
    CHECK(b && !b->product);                        // Blank string.
    CHECK(b && b->version == std::wstring(L"Caf") + wchar_t{0xE9});
    CHECK(b && !b->serial && !b->assetTag);         // Index out of range / zero.
}

TEST_CASE("truncated and corrupt tables never read out of bounds") {
    const Bytes table = sampleTable();
    std::size_t lastCount = 0;
    for (std::size_t n = 0; n <= table.size(); ++n) {
        const SmbiosTable t = parseSmbiosStructures(std::span<const std::uint8_t>(table.data(), n), 3, 3);
        CHECK(t.structures.size() >= lastCount);  // More input never yields fewer structures.
        lastCount = t.structures.size();
        for (const auto& s : t.structures) {  // Decoders must cope with whatever was parsed.
            decodeBios(s), decodeSystem(s, t), decodeBaseboard(s), decodeChassis(s), decodeProcessor(s);
            decodeMemoryArray(s), decodeMemoryDevice(s);
        }
    }
    CHECK(parseSmbiosStructures(std::span<const std::uint8_t>(table.data(), table.size()), 3, 3).truncated == false);
    CHECK(parseSmbiosStructures(std::span<const std::uint8_t>(table.data(), table.size() - 3), 3, 3).truncated);

    Bytes badLength = {1, 2, 0, 0, 0, 0};  // Structure length < 4.
    const SmbiosTable t = parseSmbiosStructures(badLength, 3, 0);
    CHECK(t.truncated && t.structures.empty() && !t.parseNote.empty());

    Bytes unterminated = {2, 4, 0, 0, 'a', 'b'};  // String never ends.
    CHECK(parseSmbiosStructures(unterminated, 3, 0).truncated);
}

TEST_CASE("byte-mutated tables decode without leaving bounds (fuzz-lite)") {
    // Flip each byte of the formatted area to 0xFF and 0x00; decoders must stay in bounds.
    const Bytes table = sampleTable();
    std::size_t decoded = 0;
    for (std::size_t i = 0; i < table.size(); ++i) {
        for (std::uint8_t v : {std::uint8_t{0x00}, std::uint8_t{0xFF}}) {
            Bytes mutated = table;
            mutated[i] = v;
            const SmbiosTable t = parseSmbiosStructures(mutated, 3, 3);
            for (const auto& s : t.structures) {
                decodeBios(s), decodeSystem(s, t), decodeBaseboard(s), decodeChassis(s), decodeProcessor(s);
                decodeMemoryArray(s), decodeMemoryDevice(s);
                ++decoded;
            }
        }
    }
    CHECK(decoded > 0);
}

TEST_CASE("raw blob header handling") {
    CHECK(!parseRawSmbiosData(Bytes{1, 2, 3}).has_value());
    Bytes blob = rawBlob(sampleTable(), 3, 3);
    blob.resize(blob.size() - 10);  // Header claims more data than present.
    const auto t = parseRawSmbiosData(blob);
    CHECK(t && t->truncated);
    Bytes empty = rawBlob({}, 3, 0);
    const auto e = parseRawSmbiosData(empty);
    CHECK(e && e->structures.empty());
}

TEST_CASE("OEM placeholders and BIOS date parsing") {
    CHECK(isOemPlaceholder(L"To Be Filled By O.E.M.") && isOemPlaceholder(L"  default STRING ") && isOemPlaceholder(L""));
    CHECK(isOemPlaceholder(L"0000000000") && isOemPlaceholder(L"System Serial Number"));
    CHECK(!isOemPlaceholder(L"B550 AORUS ELITE") && !isOemPlaceholder(L"S/N 000123"));
    CHECK(parseBiosReleaseDate(L"02/29/2024").has_value() && !parseBiosReleaseDate(L"02/29/2023"));
    CHECK(parseBiosReleaseDate(L"12/31/99")->year == 1999 && parseBiosReleaseDate(L"01/01/05")->year == 2005);
    CHECK(!parseBiosReleaseDate(L"13/01/2020") && !parseBiosReleaseDate(L"00/10/2020"));
    CHECK(!parseBiosReleaseDate(L"2020-01-01") && !parseBiosReleaseDate(L"01/01/20200") && !parseBiosReleaseDate(L""));
}
