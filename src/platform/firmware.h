// Firmware tables via GetSystemFirmwareTable (SMBIOS, ACPI) and the firmware boot type.
// Read-only OS queries; no driver, no administrator rights needed.
#pragma once

#include <windows.h>

#include <cstdint>
#include <vector>

#include "core/result.h"
#include "core/smbios.h"

namespace pchc::platform {

// Table provider signatures for GetSystemFirmwareTable.
constexpr DWORD fourCc(char a, char b, char c, char d) {
    return (static_cast<DWORD>(static_cast<unsigned char>(a)) << 24) | (static_cast<DWORD>(static_cast<unsigned char>(b)) << 16) |
           (static_cast<DWORD>(static_cast<unsigned char>(c)) << 8) | static_cast<DWORD>(static_cast<unsigned char>(d));
}
constexpr DWORD kProviderSmbios = fourCc('R', 'S', 'M', 'B');
constexpr DWORD kProviderAcpi = fourCc('A', 'C', 'P', 'I');
constexpr DWORD kProviderFirmware = fourCc('F', 'I', 'R', 'M');

// Raw bytes of one firmware table (`tableId` is 0 for RSMB).
Result<std::vector<std::uint8_t>> readFirmwareTable(DWORD provider, DWORD tableId);
// Table ids a provider exposes (ACPI signatures such as 'FACP', 'DSDT', 'SSDT'...).
Result<std::vector<DWORD>> enumFirmwareTables(DWORD provider);

// Reads and parses the SMBIOS table. A parse that stopped early is still returned (with
// SmbiosTable::truncated set) so a report can use what was readable and say what was not.
Result<SmbiosTable> readSmbios();

enum class FirmwareType { Bios, Uefi, Unknown };
Result<FirmwareType> firmwareType();

}  // namespace pchc::platform
