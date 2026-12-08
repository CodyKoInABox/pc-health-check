#include "core/smbios.h"

#include <algorithm>

#include "core/text.h"

namespace pchc {
namespace {

std::wstring unknownEnum(std::uint32_t v) { return L"Unknown (" + hex(v, 2) + L")"; }

struct EnumName {
    std::uint32_t value;
    const wchar_t* name;
};

template <std::size_t N>
std::wstring nameOf(const EnumName (&table)[N], std::uint32_t v) {
    for (const EnumName& e : table)
        if (e.value == v) return e.name;
    return unknownEnum(v);
}

constexpr EnumName kMemoryType[] = {
    {0x01, L"Other"},   {0x02, L"Unknown"},  {0x03, L"DRAM"},   {0x04, L"EDRAM"},   {0x05, L"VRAM"},
    {0x06, L"SRAM"},    {0x07, L"RAM"},      {0x08, L"ROM"},    {0x09, L"Flash"},   {0x0A, L"EEPROM"},
    {0x0B, L"FEPROM"},  {0x0C, L"EPROM"},    {0x0D, L"CDRAM"},  {0x0E, L"3DRAM"},   {0x0F, L"SDRAM"},
    {0x10, L"SGRAM"},   {0x11, L"RDRAM"},    {0x12, L"DDR"},    {0x13, L"DDR2"},    {0x14, L"DDR2 FB-DIMM"},
    {0x18, L"DDR3"},    {0x19, L"FBD2"},     {0x1A, L"DDR4"},   {0x1B, L"LPDDR"},   {0x1C, L"LPDDR2"},
    {0x1D, L"LPDDR3"},  {0x1E, L"LPDDR4"},   {0x1F, L"Logical non-volatile device"},
    {0x20, L"HBM"},     {0x21, L"HBM2"},     {0x22, L"DDR5"},   {0x23, L"LPDDR5"},  {0x24, L"HBM3"},
};

constexpr EnumName kFormFactor[] = {
    {0x01, L"Other"}, {0x02, L"Unknown"}, {0x03, L"SIMM"},   {0x04, L"SIP"},     {0x05, L"Chip"},
    {0x06, L"DIP"},   {0x07, L"ZIP"},     {0x08, L"Proprietary card"},           {0x09, L"DIMM"},
    {0x0A, L"TSOP"},  {0x0B, L"Row of chips"},               {0x0C, L"RIMM"},    {0x0D, L"SODIMM"},
    {0x0E, L"SRIMM"}, {0x0F, L"FB-DIMM"}, {0x10, L"Die"},
};

constexpr EnumName kChassisType[] = {
    {0x01, L"Other"},         {0x02, L"Unknown"},       {0x03, L"Desktop"},         {0x04, L"Low-profile desktop"},
    {0x05, L"Pizza box"},     {0x06, L"Mini tower"},    {0x07, L"Tower"},           {0x08, L"Portable"},
    {0x09, L"Laptop"},        {0x0A, L"Notebook"},      {0x0B, L"Handheld"},        {0x0C, L"Docking station"},
    {0x0D, L"All-in-one"},    {0x0E, L"Sub-notebook"},  {0x0F, L"Space-saving PC"}, {0x10, L"Lunch box"},
    {0x11, L"Main server chassis"}, {0x12, L"Expansion chassis"}, {0x13, L"Sub-chassis"},
    {0x14, L"Bus expansion chassis"}, {0x15, L"Peripheral chassis"}, {0x16, L"RAID chassis"},
    {0x17, L"Rack-mount chassis"}, {0x18, L"Sealed-case PC"}, {0x19, L"Multi-system chassis"},
    {0x1A, L"CompactPCI"},    {0x1B, L"AdvancedTCA"},   {0x1C, L"Blade"},           {0x1D, L"Blade enclosure"},
    {0x1E, L"Tablet"},        {0x1F, L"Convertible"},   {0x20, L"Detachable"},      {0x21, L"IoT gateway"},
    {0x22, L"Embedded PC"},   {0x23, L"Mini PC"},       {0x24, L"Stick PC"},
};

constexpr EnumName kArrayLocation[] = {
    {0x01, L"Other"}, {0x02, L"Unknown"}, {0x03, L"System board"}, {0x04, L"ISA add-on card"},
    {0x05, L"EISA add-on card"}, {0x06, L"PCI add-on card"}, {0x07, L"MCA add-on card"},
    {0x08, L"PCMCIA add-on card"}, {0x09, L"Proprietary add-on card"}, {0x0A, L"NuBus"},
};

constexpr EnumName kArrayUse[] = {
    {0x01, L"Other"}, {0x02, L"Unknown"}, {0x03, L"System memory"}, {0x04, L"Video memory"},
    {0x05, L"Flash memory"}, {0x06, L"Non-volatile RAM"}, {0x07, L"Cache memory"},
};

constexpr EnumName kEccType[] = {
    {0x01, L"Other"}, {0x02, L"Unknown"}, {0x03, L"None"}, {0x04, L"Parity"},
    {0x05, L"Single-bit ECC"}, {0x06, L"Multi-bit ECC"}, {0x07, L"CRC"},
};

constexpr EnumName kCpuStatus[] = {
    {0x00, L"Unknown"}, {0x01, L"Enabled"}, {0x02, L"Disabled by user"},
    {0x03, L"Disabled by firmware (POST error)"}, {0x04, L"Idle"}, {0x07, L"Other"},
};

std::wstring sanitize(std::string_view raw) {
    std::wstring w = utf8ToWide(raw);
    for (wchar_t& c : w)
        if (c < 0x20 || c == 0x7F) c = L' ';
    return std::wstring(trim(w));
}

// Fields whose raw value is the spec's "unknown" marker become nullopt.
std::optional<std::uint32_t> unlessZero(std::optional<std::uint16_t> v) {
    if (!v || *v == 0) return std::nullopt;
    return *v;
}

// Core/thread counts: an 8-bit field, with 0xFF meaning "see the 16-bit field" and 0 unknown.
std::optional<std::uint32_t> count8or16(const SmbiosStructure& s, std::size_t off8, std::size_t off16) {
    const auto b = s.u8(off8);
    if (!b || *b == 0) return std::nullopt;
    if (*b != 0xFF) return *b;
    const auto w = s.u16(off16);
    if (!w || *w == 0) return std::nullopt;
    return *w;
}

// Speed fields: 16-bit MT/s, 0 unknown, 0xFFFF means "see the 32-bit extended field".
std::optional<std::uint32_t> speed16or32(const SmbiosStructure& s, std::size_t off16, std::size_t off32) {
    const auto w = s.u16(off16);
    if (!w || *w == 0) return std::nullopt;
    if (*w != 0xFFFF) return *w;
    const auto ext = s.u32(off32);
    if (!ext || *ext == 0) return std::nullopt;
    return *ext;
}

std::optional<std::wstring> formatUuid(const SmbiosStructure& s, std::size_t off, bool littleEndianFields) {
    if (!s.has(off, 16)) return std::nullopt;
    const std::uint8_t* b = s.data.data() + off;
    const bool allZero = std::all_of(b, b + 16, [](std::uint8_t x) { return x == 0x00; });
    const bool allOnes = std::all_of(b, b + 16, [](std::uint8_t x) { return x == 0xFF; });
    if (allZero || allOnes) return std::nullopt;  // "Not present" / "not settable".
    static constexpr wchar_t kDigits[] = L"0123456789ABCDEF";
    // Display order of the 16 stored bytes: SMBIOS 2.6+ stores the first three fields little endian.
    static constexpr int kLe[16] = {3, 2, 1, 0, 5, 4, 7, 6, 8, 9, 10, 11, 12, 13, 14, 15};
    std::wstring out;
    for (int i = 0; i < 16; ++i) {
        if (i == 4 || i == 6 || i == 8 || i == 10) out.push_back(L'-');
        const std::uint8_t v = b[littleEndianFields ? kLe[i] : i];
        out.push_back(kDigits[v >> 4]);
        out.push_back(kDigits[v & 0xF]);
    }
    return out;
}

std::optional<std::uint64_t> romSize(const SmbiosStructure& s) {
    const auto b = s.u8(0x09);
    if (!b) return std::nullopt;
    if (*b != 0xFF) return (static_cast<std::uint64_t>(*b) + 1) * 64 * 1024;
    const auto ext = s.u16(0x18);
    if (!ext) return std::nullopt;
    const std::uint64_t size = *ext & 0x3FFF;
    const unsigned unit = *ext >> 14;  // 0 = MB, 1 = GB
    if (unit == 0) return size * 1024 * 1024;
    if (unit == 1) return size * 1024 * 1024 * 1024;
    return std::nullopt;
}

std::optional<int> versionByte(const SmbiosStructure& s, std::size_t off) {
    const auto b = s.u8(off);
    if (!b || *b == 0xFF) return std::nullopt;  // 0xFF = not available.
    return *b;
}

}  // namespace

// ---- SmbiosStructure ---------------------------------------------------------------

std::optional<std::uint8_t> SmbiosStructure::u8(std::size_t o) const {
    if (!has(o, 1)) return std::nullopt;
    return data[o];
}
std::optional<std::uint16_t> SmbiosStructure::u16(std::size_t o) const {
    if (!has(o, 2)) return std::nullopt;
    return static_cast<std::uint16_t>(data[o] | (data[o + 1] << 8));
}
std::optional<std::uint32_t> SmbiosStructure::u32(std::size_t o) const {
    if (!has(o, 4)) return std::nullopt;
    return static_cast<std::uint32_t>(data[o]) | (static_cast<std::uint32_t>(data[o + 1]) << 8) |
           (static_cast<std::uint32_t>(data[o + 2]) << 16) | (static_cast<std::uint32_t>(data[o + 3]) << 24);
}
std::optional<std::uint64_t> SmbiosStructure::u64(std::size_t o) const {
    const auto lo = u32(o), hi = u32(o + 4);
    if (!lo || !hi) return std::nullopt;
    return *lo | (static_cast<std::uint64_t>(*hi) << 32);
}
std::optional<std::wstring> SmbiosStructure::str(std::size_t o) const {
    const auto index = u8(o);
    if (!index || *index == 0 || *index > strings.size()) return std::nullopt;
    std::wstring w = sanitize(strings[*index - 1]);
    if (w.empty()) return std::nullopt;
    return w;
}

std::vector<const SmbiosStructure*> SmbiosTable::ofType(std::uint8_t type) const {
    std::vector<const SmbiosStructure*> out;
    for (const SmbiosStructure& s : structures)
        if (s.type == type) out.push_back(&s);
    return out;
}

// ---- Parsing -----------------------------------------------------------------------

SmbiosTable parseSmbiosStructures(std::span<const std::uint8_t> t, int major, int minor) {
    SmbiosTable table;
    table.majorVersion = major;
    table.minorVersion = minor;

    auto truncate = [&](const wchar_t* why) {
        table.truncated = true;
        table.parseNote = why;
    };

    std::size_t pos = 0;
    while (pos < t.size()) {
        if (pos + 4 > t.size()) {
            truncate(L"Table ends inside a structure header.");
            break;
        }
        const std::uint8_t type = t[pos];
        const std::size_t length = t[pos + 1];
        if (length < 4) {
            truncate(L"Structure with an impossible length (< 4); the rest of the table was not parsed.");
            break;
        }
        if (pos + length > t.size()) {
            truncate(L"Table ends inside a structure's formatted area.");
            break;
        }

        SmbiosStructure s;
        s.type = type;
        s.handle = static_cast<std::uint16_t>(t[pos + 2] | (t[pos + 3] << 8));
        s.data.assign(t.begin() + static_cast<std::ptrdiff_t>(pos), t.begin() + static_cast<std::ptrdiff_t>(pos + length));

        // String set: NUL-terminated strings closed by an extra NUL ("\0\0" when empty).
        std::size_t p = pos + length;
        bool closed = false;
        while (p < t.size()) {
            if (t[p] == 0) {  // Empty set (first byte) or terminator after the last string.
                if (s.strings.empty()) {
                    if (p + 1 >= t.size()) break;  // Missing the second NUL.
                    ++p;
                }
                ++p;
                closed = true;
                break;
            }
            std::size_t end = p;
            while (end < t.size() && t[end] != 0) ++end;
            if (end >= t.size()) break;  // String never terminated.
            s.strings.emplace_back(reinterpret_cast<const char*>(t.data() + p), end - p);
            p = end + 1;
        }
        if (!closed) {
            truncate(L"Table ends inside a structure's string set.");
            break;
        }

        const bool endOfTable = type == 127;
        table.structures.push_back(std::move(s));
        pos = p;
        if (endOfTable) break;
    }
    return table;
}

std::optional<SmbiosTable> parseRawSmbiosData(std::span<const std::uint8_t> blob) {
    if (blob.size() < 8) return std::nullopt;
    const std::size_t declared = static_cast<std::size_t>(blob[4]) | (static_cast<std::size_t>(blob[5]) << 8) |
                                 (static_cast<std::size_t>(blob[6]) << 16) | (static_cast<std::size_t>(blob[7]) << 24);
    const std::size_t available = blob.size() - 8;
    const std::size_t used = std::min(declared, available);
    SmbiosTable table = parseSmbiosStructures(blob.subspan(8, used), blob[1], blob[2]);
    if (declared > available && !table.truncated) {
        table.truncated = true;
        table.parseNote = L"The firmware reported a longer table than was returned.";
    }
    return table;
}

// ---- Typed decoders ----------------------------------------------------------------

std::optional<SmbiosBios> decodeBios(const SmbiosStructure& s) {
    if (s.type != 0 || s.length() < 0x12) return std::nullopt;
    SmbiosBios b;
    b.vendor = s.str(0x04);
    b.version = s.str(0x05);
    b.releaseDate = s.str(0x08);
    b.romSizeBytes = romSize(s);
    b.biosMajor = versionByte(s, 0x14);
    b.biosMinor = versionByte(s, 0x15);
    b.ecMajor = versionByte(s, 0x16);
    b.ecMinor = versionByte(s, 0x17);
    return b;
}

std::optional<SmbiosSystem> decodeSystem(const SmbiosStructure& s, const SmbiosTable& table) {
    if (s.type != 1 || s.length() < 0x08) return std::nullopt;
    SmbiosSystem r;
    r.manufacturer = s.str(0x04);
    r.product = s.str(0x05);
    r.version = s.str(0x06);
    r.serial = s.str(0x07);
    r.uuid = formatUuid(s, 0x08, table.versionAtLeast(2, 6));
    r.sku = s.str(0x19);
    r.family = s.str(0x1A);
    return r;
}

std::optional<SmbiosBaseboard> decodeBaseboard(const SmbiosStructure& s) {
    if (s.type != 2 || s.length() < 0x08) return std::nullopt;
    SmbiosBaseboard r;
    r.manufacturer = s.str(0x04);
    r.product = s.str(0x05);
    r.version = s.str(0x06);
    r.serial = s.str(0x07);
    r.assetTag = s.str(0x08);
    return r;
}

std::optional<SmbiosChassis> decodeChassis(const SmbiosStructure& s) {
    if (s.type != 3 || s.length() < 0x09) return std::nullopt;
    SmbiosChassis r;
    r.manufacturer = s.str(0x04);
    r.typeName = nameOf(kChassisType, *s.u8(0x05) & 0x7Fu);  // Bit 7 is the chassis lock flag.
    r.version = s.str(0x06);
    r.serial = s.str(0x07);
    r.assetTag = s.str(0x08);
    return r;
}

std::optional<SmbiosProcessor> decodeProcessor(const SmbiosStructure& s) {
    if (s.type != 4 || s.length() < 0x1A) return std::nullopt;
    SmbiosProcessor r;
    r.socket = s.str(0x04);
    r.manufacturer = s.str(0x07);
    r.version = s.str(0x10);
    r.externalClockMHz = unlessZero(s.u16(0x12));
    r.maxSpeedMHz = unlessZero(s.u16(0x14));
    r.currentSpeedMHz = unlessZero(s.u16(0x16));
    const std::uint8_t status = *s.u8(0x18);
    r.socketPopulated = (status & 0x40) != 0;
    r.status = nameOf(kCpuStatus, status & 0x07u);
    r.cores = count8or16(s, 0x23, 0x2A);
    r.enabledCores = count8or16(s, 0x24, 0x2C);
    r.threads = count8or16(s, 0x25, 0x2E);
    return r;
}

std::optional<SmbiosMemoryArray> decodeMemoryArray(const SmbiosStructure& s) {
    if (s.type != 16 || s.length() < 0x0F) return std::nullopt;
    SmbiosMemoryArray r;
    r.handle = s.handle;
    r.location = nameOf(kArrayLocation, *s.u8(0x04));
    r.use = nameOf(kArrayUse, *s.u8(0x05));
    r.errorCorrection = nameOf(kEccType, *s.u8(0x06));
    const std::uint32_t kb = *s.u32(0x07);
    if (kb == 0x80000000u) {
        r.maxCapacityBytes = s.u64(0x0F);  // Extended capacity, already in bytes.
    } else {
        r.maxCapacityBytes = static_cast<std::uint64_t>(kb) * 1024;
    }
    r.deviceSlots = s.u16(0x0D);
    return r;
}

std::optional<SmbiosMemoryDevice> decodeMemoryDevice(const SmbiosStructure& s) {
    if (s.type != 17 || s.length() < 0x15) return std::nullopt;
    SmbiosMemoryDevice r;
    r.handle = s.handle;
    r.arrayHandle = s.u16(0x04);
    r.deviceLocator = s.str(0x10);
    r.bankLocator = s.str(0x11);

    const std::uint16_t rawSize = *s.u16(0x0C);
    if (rawSize == 0) {
        r.populated = false;
        r.sizeBytes = 0;
    } else if (rawSize == 0xFFFF) {
        // Size unknown: say nothing about it.
    } else if (rawSize == 0x7FFF) {
        const auto ext = s.u32(0x1C);
        if (ext && (*ext & 0x7FFFFFFFu) != 0) {
            r.populated = true;
            r.sizeBytes = static_cast<std::uint64_t>(*ext & 0x7FFFFFFFu) * 1024 * 1024;
        }
    } else {
        r.populated = true;
        const std::uint64_t value = rawSize & 0x7FFFu;
        r.sizeBytes = (rawSize & 0x8000u) ? value * 1024 : value * 1024 * 1024;  // KB or MB.
    }

    auto width = [&](std::size_t off) -> std::optional<std::uint16_t> {
        const auto w = s.u16(off);
        if (!w || *w == 0xFFFF) return std::nullopt;
        return w;
    };
    r.totalWidthBits = width(0x08);
    r.dataWidthBits = width(0x0A);
    if (r.populated.value_or(false) && r.totalWidthBits && r.dataWidthBits && *r.dataWidthBits != 0)
        r.ecc = *r.totalWidthBits > *r.dataWidthBits;

    r.formFactor = nameOf(kFormFactor, *s.u8(0x0E));
    r.memoryType = nameOf(kMemoryType, *s.u8(0x12));
    r.speedMTs = speed16or32(s, 0x15, 0x54);
    r.manufacturer = s.str(0x17);
    r.serial = s.str(0x18);
    r.assetTag = s.str(0x19);
    r.partNumber = s.str(0x1A);
    if (const auto attr = s.u8(0x1B); attr && (*attr & 0x0F) != 0) r.rank = static_cast<std::uint8_t>(*attr & 0x0F);
    r.configuredSpeedMTs = speed16or32(s, 0x20, 0x58);
    auto voltage = [&](std::size_t off) -> std::optional<std::uint16_t> {
        const auto v = s.u16(off);
        if (!v || *v == 0) return std::nullopt;
        return v;
    };
    r.minVoltageMv = voltage(0x22);
    r.maxVoltageMv = voltage(0x24);
    r.configuredVoltageMv = voltage(0x26);
    return r;
}

std::vector<SmbiosProcessor> processors(const SmbiosTable& t) {
    std::vector<SmbiosProcessor> out;
    for (const SmbiosStructure* s : t.ofType(4))
        if (auto p = decodeProcessor(*s)) out.push_back(std::move(*p));
    return out;
}

std::vector<SmbiosMemoryArray> memoryArrays(const SmbiosTable& t) {
    std::vector<SmbiosMemoryArray> out;
    for (const SmbiosStructure* s : t.ofType(16))
        if (auto a = decodeMemoryArray(*s)) out.push_back(std::move(*a));
    return out;
}

std::vector<SmbiosMemoryDevice> memoryDevices(const SmbiosTable& t) {
    std::vector<SmbiosMemoryDevice> out;
    for (const SmbiosStructure* s : t.ofType(17))
        if (auto d = decodeMemoryDevice(*s)) out.push_back(std::move(*d));
    return out;
}

// ---- Helpers -----------------------------------------------------------------------

bool isOemPlaceholder(std::wstring_view raw) {
    const std::wstring_view s = trim(raw);
    if (s.empty()) return true;
    static constexpr const wchar_t* kPlaceholders[] = {
        L"To Be Filled By O.E.M.", L"To be filled by O.E.M.", L"Default string", L"Default String",
        L"System Product Name",    L"System manufacturer",    L"System Version", L"System Serial Number",
        L"Base Board Serial Number", L"Chassis Manufacturer", L"Chassis Version", L"Chassis Serial Number",
        L"Not Specified",          L"Not Applicable",         L"N/A",            L"None",
        L"Unknown",                L"O.E.M.",                 L"OEM",            L"Type1ProductConfigId",
        L"Undefined",              L"123456789",              L"0123456789",
    };
    for (const wchar_t* p : kPlaceholders)
        if (equalsNoCase(s, p)) return true;
    // All zeros (any length), e.g. "0000000000".
    return std::all_of(s.begin(), s.end(), [](wchar_t c) { return c == L'0'; });
}

std::optional<CalendarDate> parseBiosReleaseDate(std::wstring_view s) {
    s = trim(s);
    const std::size_t a = s.find(L'/');
    const std::size_t b = a == std::wstring_view::npos ? a : s.find(L'/', a + 1);
    if (b == std::wstring_view::npos) return std::nullopt;
    const auto month = parseUInt64(s.substr(0, a));
    const auto day = parseUInt64(s.substr(a + 1, b - a - 1));
    const std::wstring_view yearText = s.substr(b + 1);
    auto year = parseUInt64(yearText);
    if (!month || !day || !year) return std::nullopt;
    if (yearText.size() == 2) {
        year = *year < 80 ? 2000 + *year : 1900 + *year;
    } else if (yearText.size() != 4 || *year < 1970 || *year > 2199) {
        return std::nullopt;
    }
    const bool leap = (*year % 4 == 0 && *year % 100 != 0) || *year % 400 == 0;
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (*month < 1 || *month > 12) return std::nullopt;
    const int maxDay = kDays[*month - 1] + ((*month == 2 && leap) ? 1 : 0);
    if (*day < 1 || *day > static_cast<std::uint64_t>(maxDay)) return std::nullopt;
    return CalendarDate{static_cast<int>(*year), static_cast<int>(*month), static_cast<int>(*day)};
}

}  // namespace pchc
