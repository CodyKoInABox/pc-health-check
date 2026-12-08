// ATA SMART: the four read-only commands this app may send, and parsers for what they return.
//
// Sources: ATA/ATAPI Command Set (ACS-3) for IDENTIFY DEVICE and SMART; the SMART data and
// threshold sector layouts are the de-facto layout every vendor uses (the threshold sector
// is obsolete in ACS but still answered by drives), as documented by smartmontools.
// SAT-4 (SCSI / ATA Translation) for ATA PASS-THROUGH (12) and (16) and the sense data that
// carries the ATA registers back.
//
// Safety: commands are named by `AtaReadCommand` and only `ataTaskFile` turns them into
// registers. There is no way to build any other command (writes, SMART ENABLE, self-tests,
// vendor-specific) through this header.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/result.h"

namespace pchc::storage {

enum class AtaReadCommand {
    Identify,             // IDENTIFY DEVICE (ECh), 512 bytes in.
    SmartReadData,        // SMART READ DATA (B0h / D0h), 512 bytes in.
    SmartReadThresholds,  // SMART READ ATTRIBUTE THRESHOLDS (B0h / D1h), 512 bytes in.
    SmartReturnStatus,    // SMART RETURN STATUS (B0h / DAh), no data; answer in LBA mid/high.
};

// The 28-bit ATA task file, in the order Windows' ATA_PASS_THROUGH_EX CurrentTaskFile uses.
struct AtaTaskFile {
    std::uint8_t features = 0, sectorCount = 0, lbaLow = 0, lbaMid = 0, lbaHigh = 0, device = 0, command = 0;
};
AtaTaskFile ataTaskFile(AtaReadCommand cmd);
bool ataCommandReturnsData(AtaReadCommand cmd);  // false only for SMART RETURN STATUS.
inline constexpr std::size_t kAtaSectorSize = 512;

// SAT ATA PASS-THROUGH CDBs. Data-in commands use PIO Data-In with the length in sectors;
// RETURN STATUS uses Non-data with CK_COND so the device's registers come back as sense data.
std::array<std::uint8_t, 16> satCdb16(AtaReadCommand cmd);
std::array<std::uint8_t, 12> satCdb12(AtaReadCommand cmd);

// ATA registers recovered from SAT sense data (descriptor format 72h/73h with the ATA Status
// Return descriptor 09h, or fixed format 70h/71h as defined by SAT).
struct AtaRegisters {
    std::uint8_t error = 0, status = 0, lbaMid = 0, lbaHigh = 0;
};
Result<AtaRegisters> parseSatSense(std::span<const std::uint8_t> sense);
// The SCSI sense key (0-15) of fixed or descriptor sense data; nullopt if unrecognized.
std::optional<std::uint8_t> senseKey(std::span<const std::uint8_t> sense);

// SMART RETURN STATUS: LBA mid/high 4Fh/C2h = passed, F4h/2Ch = threshold exceeded.
// Anything else means the drive (or a bridge) did not really answer.
Result<bool> decodeSmartReturnStatus(std::uint8_t lbaMid, std::uint8_t lbaHigh);

// Sum of all 512 bytes is 0 mod 256 (byte 511 is the checksum).
bool ataSectorChecksumOk(std::span<const std::uint8_t> sector);

struct AtaIdentify {
    std::wstring model, serial, firmware;  // Words 27-46, 10-19, 23-26 (byte-swapped ASCII, trimmed).
    bool smartSupported = false;           // Word 82 bit 0.
    bool smartEnabled = false;             // Word 85 bit 0.
    bool trimSupported = false;            // Word 169 bit 0.
    // Word 217: 1 = non-rotating (SSD), 0401h-FFFEh = RPM; nullopt = not reported.
    std::optional<std::uint16_t> rotationRate;
};
// Fails on short buffers, all-zero data (a bridge that did not pass the command), and a bad
// integrity word (word 255 signature A5h with a checksum that does not add up).
Result<AtaIdentify> parseAtaIdentify(std::span<const std::uint8_t> sector);

struct AtaAttributeValue {
    std::uint8_t id = 0;
    std::uint16_t flags = 0;  // Bit 0 = pre-failure, bit 1 = updated online.
    std::uint8_t current = 0, worst = 0;
    std::array<std::uint8_t, 6> raw{};
    std::uint64_t raw48() const;
};
struct AtaSmartData {
    std::uint16_t revision = 0;
    std::vector<AtaAttributeValue> attributes;  // Only slots with a non-zero id, in table order.
};
// 30 slots of 12 bytes from offset 2. Fails on short buffers, all-zero data and bad checksums.
Result<AtaSmartData> parseAtaSmartData(std::span<const std::uint8_t> sector);

struct AtaThreshold {
    std::uint8_t id = 0, threshold = 0;
};
Result<std::vector<AtaThreshold>> parseAtaSmartThresholds(std::span<const std::uint8_t> sector);

}  // namespace pchc::storage
