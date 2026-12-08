// SMBIOS / DMI table parser (DMTF DSP0134). Pure and portable: input is the raw table
// bytes, so it is unit-tested on Linux with synthetic blobs and never touches the OS.
//
// Rules the parser follows so the report never states something the firmware did not say:
//  * Every read is bounds-checked; a truncated or corrupt table yields the structures
//    parsed so far plus `truncated = true`.
//  * A field is present only if the structure is long enough to contain it (structure
//    length, not the SMBIOS version, decides) and its raw value is not the spec's
//    "unknown" marker. Unknown stays `nullopt`; it is never replaced by a default.
//  * Enumerations the parser does not know are rendered as "Unknown (0x..)".
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace pchc {

struct SmbiosStructure {
    std::uint8_t type = 0;
    std::uint16_t handle = 0;
    std::vector<std::uint8_t> data;  // The formatted area including the 4-byte header.
    std::vector<std::string> strings;  // String set; strings[0] is string number 1.

    std::size_t length() const { return data.size(); }
    bool has(std::size_t offset, std::size_t size) const { return offset + size <= data.size(); }
    std::optional<std::uint8_t> u8(std::size_t offset) const;
    std::optional<std::uint16_t> u16(std::size_t offset) const;
    std::optional<std::uint32_t> u32(std::size_t offset) const;
    std::optional<std::uint64_t> u64(std::size_t offset) const;
    // Reads the string-number byte at `offset` and returns that string (trimmed). Empty when
    // the number is 0 ("no string"), out of range, or the string is blank.
    std::optional<std::wstring> str(std::size_t offset) const;
};

struct SmbiosTable {
    int majorVersion = 0;
    int minorVersion = 0;
    std::vector<SmbiosStructure> structures;
    bool truncated = false;       // Table ended mid-structure or without an end-of-table marker.
    std::wstring parseNote;       // Why it is truncated, for the report's evidence.

    std::vector<const SmbiosStructure*> ofType(std::uint8_t type) const;
    bool versionAtLeast(int major, int minor) const {
        return majorVersion > major || (majorVersion == major && minorVersion >= minor);
    }
};

// Windows' GetSystemFirmwareTable('RSMB') blob: 8-byte header (calling method, version,
// DMI revision, table length) followed by the structure table.
std::optional<SmbiosTable> parseRawSmbiosData(std::span<const std::uint8_t> blob);
// A bare structure table (e.g. Linux /sys/firmware/dmi/tables/DMI) with a known version.
SmbiosTable parseSmbiosStructures(std::span<const std::uint8_t> table, int major, int minor);

// ---- Typed views over common structures --------------------------------------------

struct SmbiosBios {  // Type 0
    std::optional<std::wstring> vendor, version, releaseDate;
    std::optional<std::uint64_t> romSizeBytes;
    std::optional<int> biosMajor, biosMinor;  // System BIOS release.
    std::optional<int> ecMajor, ecMinor;      // Embedded controller firmware release.
};

struct SmbiosSystem {  // Type 1
    std::optional<std::wstring> manufacturer, product, version, serial, sku, family;
    std::optional<std::wstring> uuid;  // Absent when "not set" (all 00 or all FF).
};

struct SmbiosBaseboard {  // Type 2
    std::optional<std::wstring> manufacturer, product, version, serial, assetTag;
};

struct SmbiosChassis {  // Type 3
    std::optional<std::wstring> manufacturer, version, serial, assetTag;
    std::wstring typeName;
};

struct SmbiosProcessor {  // Type 4
    std::optional<std::wstring> socket, manufacturer, version;  // `version` is the brand string.
    std::optional<std::uint32_t> externalClockMHz, maxSpeedMHz, currentSpeedMHz;
    std::optional<std::uint32_t> cores, enabledCores, threads;
    bool socketPopulated = false;
    std::wstring status;  // "Enabled", "Disabled by user", ...
};

struct SmbiosMemoryArray {  // Type 16
    std::uint16_t handle = 0;
    std::wstring location, use, errorCorrection;
    std::optional<std::uint64_t> maxCapacityBytes;
    std::optional<std::uint16_t> deviceSlots;
};

struct SmbiosMemoryDevice {  // Type 17
    std::uint16_t handle = 0;
    std::optional<std::uint16_t> arrayHandle;
    std::optional<std::wstring> deviceLocator, bankLocator;
    std::optional<std::wstring> manufacturer, serial, assetTag, partNumber;
    std::optional<bool> populated;               // False: slot reports "no module". Absent: size unknown.
    std::optional<std::uint64_t> sizeBytes;      // Empty slot: 0. Unknown size: nullopt.
    std::optional<std::uint16_t> totalWidthBits, dataWidthBits;
    std::wstring formFactor, memoryType;
    std::optional<std::uint32_t> speedMTs;            // Rated speed (SMBIOS "Speed", MT/s).
    std::optional<std::uint32_t> configuredSpeedMTs;  // Speed the slot actually runs at.
    std::optional<std::uint16_t> minVoltageMv, maxVoltageMv, configuredVoltageMv;
    std::optional<std::uint8_t> rank;
    std::optional<bool> ecc;  // total width > data width. Absent when widths are unknown.
};

std::optional<SmbiosBios> decodeBios(const SmbiosStructure& s);
std::optional<SmbiosSystem> decodeSystem(const SmbiosStructure& s, const SmbiosTable& table);
std::optional<SmbiosBaseboard> decodeBaseboard(const SmbiosStructure& s);
std::optional<SmbiosChassis> decodeChassis(const SmbiosStructure& s);
std::optional<SmbiosProcessor> decodeProcessor(const SmbiosStructure& s);
std::optional<SmbiosMemoryArray> decodeMemoryArray(const SmbiosStructure& s);
std::optional<SmbiosMemoryDevice> decodeMemoryDevice(const SmbiosStructure& s);

// Convenience: decode every structure of a type, skipping ones too short to decode.
std::vector<SmbiosProcessor> processors(const SmbiosTable& t);
std::vector<SmbiosMemoryArray> memoryArrays(const SmbiosTable& t);
std::vector<SmbiosMemoryDevice> memoryDevices(const SmbiosTable& t);

// OEMs often leave "To Be Filled By O.E.M.", "Default string", "None"... in fields.
// True for those placeholders, so a report can say "not filled in by the manufacturer"
// instead of presenting them as real data.
bool isOemPlaceholder(std::wstring_view s);

struct CalendarDate {
    int year = 0, month = 0, day = 0;
};
// SMBIOS BIOS release date, "MM/DD/YYYY" (also accepts "MM/DD/YY": 2-digit years < 80 map
// to 20xx, otherwise 19xx). Rejects impossible dates.
std::optional<CalendarDate> parseBiosReleaseDate(std::wstring_view s);

}  // namespace pchc
