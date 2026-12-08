#include "core/storage/ata.h"

#include <algorithm>

#include "core/storage/byte_reader.h"

namespace pchc::storage {
namespace {

constexpr std::uint8_t kCmdIdentify = 0xEC;
constexpr std::uint8_t kCmdSmart = 0xB0;
constexpr std::uint8_t kSmartReadData = 0xD0;
constexpr std::uint8_t kSmartReadThresholds = 0xD1;
constexpr std::uint8_t kSmartReturnStatus = 0xDA;
constexpr std::uint8_t kSmartLbaMid = 0x4F;   // SMART signature, required by every SMART command.
constexpr std::uint8_t kSmartLbaHigh = 0xC2;
constexpr std::uint8_t kSmartFailLbaMid = 0xF4;
constexpr std::uint8_t kSmartFailLbaHigh = 0x2C;
constexpr std::uint8_t kDeviceLegacy = 0xA0;  // Obsolete bits 7 and 5 set, as legacy hosts send.

constexpr std::size_t kSlots = 30;
constexpr std::size_t kSlotSize = 12;
constexpr std::size_t kTableOffset = 2;

// SAT protocol field values and the byte-2 flags.
constexpr std::uint8_t kProtoNonData = 3;
constexpr std::uint8_t kProtoPioIn = 4;
constexpr std::uint8_t kFlagsPioIn = 0x0E;    // T_DIR=1 (in), BYTE_BLOCK=1, T_LENGTH=2 (sector count).
constexpr std::uint8_t kFlagsCheckCond = 0x20;  // CK_COND=1: return the registers as sense data.

Result<std::span<const std::uint8_t>> sector(std::span<const std::uint8_t> b, const wchar_t* what) {
    if (b.size() < kAtaSectorSize)
        return Result<std::span<const std::uint8_t>>::fail(std::wstring(what) + L" is truncated (" +
                                                           std::to_wstring(b.size()) + L" of 512 bytes)");
    b = b.first(kAtaSectorSize);
    if (std::all_of(b.begin(), b.end(), [](std::uint8_t x) { return x == 0; }))
        return Result<std::span<const std::uint8_t>>::fail(std::wstring(what) + L" came back empty (all zeros)");
    return b;
}

// ATA strings store two characters per 16-bit word, high byte first.
std::wstring ataString(std::span<const std::uint8_t> s, std::size_t firstWord, std::size_t words) {
    std::wstring out;
    for (std::size_t w = firstWord; w < firstWord + words; ++w) {
        for (const std::size_t i : {2 * w + 1, 2 * w}) {
            const std::uint8_t ch = s[i];
            out.push_back(ch >= 0x20 && ch < 0x7F ? static_cast<wchar_t>(ch) : L'?');
        }
    }
    const auto first = out.find_first_not_of(L' ');
    if (first == std::wstring::npos) return {};
    return out.substr(first, out.find_last_not_of(L' ') - first + 1);
}

std::uint8_t protocolOf(AtaReadCommand cmd) { return ataCommandReturnsData(cmd) ? kProtoPioIn : kProtoNonData; }
std::uint8_t flagsOf(AtaReadCommand cmd) { return ataCommandReturnsData(cmd) ? kFlagsPioIn : kFlagsCheckCond; }

}  // namespace

AtaTaskFile ataTaskFile(AtaReadCommand cmd) {
    AtaTaskFile t;
    t.device = kDeviceLegacy;
    switch (cmd) {
        case AtaReadCommand::Identify:
            t.command = kCmdIdentify;
            t.sectorCount = 1;
            return t;
        case AtaReadCommand::SmartReadData: t.features = kSmartReadData; break;
        case AtaReadCommand::SmartReadThresholds: t.features = kSmartReadThresholds; break;
        case AtaReadCommand::SmartReturnStatus: t.features = kSmartReturnStatus; break;
    }
    t.command = kCmdSmart;
    t.lbaMid = kSmartLbaMid;
    t.lbaHigh = kSmartLbaHigh;
    if (ataCommandReturnsData(cmd)) t.sectorCount = t.lbaLow = 1;
    return t;
}

bool ataCommandReturnsData(AtaReadCommand cmd) { return cmd != AtaReadCommand::SmartReturnStatus; }

std::array<std::uint8_t, 16> satCdb16(AtaReadCommand cmd) {
    const AtaTaskFile t = ataTaskFile(cmd);
    std::array<std::uint8_t, 16> c{};
    c[0] = 0x85;
    c[1] = static_cast<std::uint8_t>(protocolOf(cmd) << 1);  // EXTEND = 0 (28-bit command).
    c[2] = flagsOf(cmd);
    c[4] = t.features;
    c[6] = t.sectorCount;
    c[8] = t.lbaLow;
    c[10] = t.lbaMid;
    c[12] = t.lbaHigh;
    c[13] = t.device;
    c[14] = t.command;
    return c;
}

std::array<std::uint8_t, 12> satCdb12(AtaReadCommand cmd) {
    const AtaTaskFile t = ataTaskFile(cmd);
    std::array<std::uint8_t, 12> c{};
    c[0] = 0xA1;
    c[1] = static_cast<std::uint8_t>(protocolOf(cmd) << 1);
    c[2] = flagsOf(cmd);
    c[3] = t.features;
    c[4] = t.sectorCount;
    c[5] = t.lbaLow;
    c[6] = t.lbaMid;
    c[7] = t.lbaHigh;
    c[8] = t.device;
    c[9] = t.command;
    return c;
}

Result<AtaRegisters> parseSatSense(std::span<const std::uint8_t> sense) {
    if (sense.empty()) return Result<AtaRegisters>::fail(L"No sense data was returned");
    const std::uint8_t code = sense[0] & 0x7F;
    ByteReader r(sense);
    if (code == 0x72 || code == 0x73) {
        // Descriptor format: 8-byte header, then descriptors (type, additional length, ...).
        const std::size_t total = std::min<std::size_t>(sense.size(), 8 + std::size_t{r.u8(7).value_or(0)});
        for (std::size_t off = 8; off + 2 <= total;) {
            const std::uint8_t type = sense[off];
            const std::size_t len = 2 + std::size_t{sense[off + 1]};
            if (off + len > total) break;
            if (type == 0x09 && len >= 14) {
                AtaRegisters a;
                a.error = sense[off + 3];
                a.lbaMid = sense[off + 9];
                a.lbaHigh = sense[off + 11];
                a.status = sense[off + 13];
                return a;
            }
            off += len;
        }
        return Result<AtaRegisters>::fail(L"The sense data has no ATA status descriptor");
    }
    if (code == 0x70 || code == 0x71) {
        // Fixed format: INFORMATION = error, status, device, count; COMMAND-SPECIFIC
        // INFORMATION = flags, LBA low, LBA mid, LBA high.
        if (!r.has(0, 12)) return Result<AtaRegisters>::fail(L"The sense data is truncated");
        if ((sense[2] & 0x0F) != 0x01 && (sense[2] & 0x0F) != 0x00)  // RECOVERED ERROR / NO SENSE.
            return Result<AtaRegisters>::fail(L"The device rejected the command (sense key " +
                                              std::to_wstring(sense[2] & 0x0F) + L")");
        AtaRegisters a;
        a.error = sense[3];
        a.status = sense[4];
        a.lbaMid = sense[10];
        a.lbaHigh = sense[11];
        return a;
    }
    return Result<AtaRegisters>::fail(L"Unrecognized sense data format");
}

std::optional<std::uint8_t> senseKey(std::span<const std::uint8_t> sense) {
    if (sense.empty()) return std::nullopt;
    const std::uint8_t code = sense[0] & 0x7F;
    if ((code == 0x72 || code == 0x73) && sense.size() >= 2) return static_cast<std::uint8_t>(sense[1] & 0x0F);
    if ((code == 0x70 || code == 0x71) && sense.size() >= 3) return static_cast<std::uint8_t>(sense[2] & 0x0F);
    return std::nullopt;
}

Result<bool> decodeSmartReturnStatus(std::uint8_t lbaMid, std::uint8_t lbaHigh) {
    if (lbaMid == kSmartLbaMid && lbaHigh == kSmartLbaHigh) return true;
    if (lbaMid == kSmartFailLbaMid && lbaHigh == kSmartFailLbaHigh) return false;
    return Result<bool>::fail(L"The drive's SMART status answer was not recognized");
}

bool ataSectorChecksumOk(std::span<const std::uint8_t> s) {
    if (s.size() < kAtaSectorSize) return false;
    unsigned sum = 0;
    for (std::size_t i = 0; i < kAtaSectorSize; ++i) sum += s[i];
    return (sum & 0xFF) == 0;
}

Result<AtaIdentify> parseAtaIdentify(std::span<const std::uint8_t> bytes) {
    const auto s = sector(bytes, L"IDENTIFY DEVICE data");
    if (!s) return Failure{s.error()};
    ByteReader r(*s);
    const auto word = [&](std::size_t w) { return *r.u16(2 * w); };
    if ((word(255) & 0xFF) == 0xA5 && !ataSectorChecksumOk(*s))
        return Result<AtaIdentify>::fail(L"IDENTIFY DEVICE data failed its checksum");
    AtaIdentify id;
    id.serial = ataString(*s, 10, 10);
    id.firmware = ataString(*s, 23, 4);
    id.model = ataString(*s, 27, 20);
    // Words 82/85 are valid only when bit 14 is set and bit 15 clear.
    const auto valid = [](std::uint16_t w) { return (w & 0xC000) == 0x4000; };
    id.smartSupported = valid(word(83)) && (word(82) & 1);
    id.smartEnabled = valid(word(87)) && (word(85) & 1);
    id.trimSupported = word(169) & 1;
    const std::uint16_t rpm = word(217);
    if (rpm == 1 || (rpm >= 0x0401 && rpm <= 0xFFFE)) id.rotationRate = rpm;
    return id;
}

std::uint64_t AtaAttributeValue::raw48() const {
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < raw.size(); ++i) v |= std::uint64_t{raw[i]} << (8 * i);
    return v;
}

Result<AtaSmartData> parseAtaSmartData(std::span<const std::uint8_t> bytes) {
    const auto s = sector(bytes, L"SMART data");
    if (!s) return Failure{s.error()};
    if (!ataSectorChecksumOk(*s)) return Result<AtaSmartData>::fail(L"SMART data failed its checksum");
    ByteReader r(*s);
    AtaSmartData d;
    d.revision = *r.u16(0);
    for (std::size_t i = 0; i < kSlots; ++i) {
        const std::size_t off = kTableOffset + i * kSlotSize;
        if ((*s)[off] == 0) continue;
        AtaAttributeValue a;
        a.id = (*s)[off];
        a.flags = *r.u16(off + 1);
        a.current = (*s)[off + 3];
        a.worst = (*s)[off + 4];
        std::copy_n(s->begin() + static_cast<std::ptrdiff_t>(off + 5), 6, a.raw.begin());
        d.attributes.push_back(a);
    }
    return d;
}

Result<std::vector<AtaThreshold>> parseAtaSmartThresholds(std::span<const std::uint8_t> bytes) {
    const auto s = sector(bytes, L"SMART threshold data");
    if (!s) return Failure{s.error()};
    if (!ataSectorChecksumOk(*s))
        return Result<std::vector<AtaThreshold>>::fail(L"SMART threshold data failed its checksum");
    std::vector<AtaThreshold> out;
    for (std::size_t i = 0; i < kSlots; ++i) {
        const std::size_t off = kTableOffset + i * kSlotSize;
        if ((*s)[off] != 0) out.push_back({(*s)[off], (*s)[off + 1]});
    }
    return out;
}

}  // namespace pchc::storage
