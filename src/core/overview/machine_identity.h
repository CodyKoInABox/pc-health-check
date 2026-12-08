// Who made this computer and what firmware it runs: maker, model, board, chassis,
// BIOS/UEFI version, date and age. Pure; the platform layer supplies SMBIOS + registry data.
//
// Two independent sources are consulted for every field, in this order:
//   1. the SMBIOS table (what the firmware itself reports), and
//   2. the registry copy Windows makes of it at boot (HKLM\HARDWARE\DESCRIPTION\System\BIOS),
//      which is readable even when the raw firmware table is not.
// OEM placeholders ("To Be Filled By O.E.M.", "Default string") are not data: they are
// skipped, and if nothing real remains the field is unavailable with that explanation.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "core/result.h"
#include "core/smbios.h"

namespace pchc::overview {

struct RegistryBiosKey {  // HKLM\HARDWARE\DESCRIPTION\System\BIOS
    Result<std::wstring> systemManufacturer, systemProductName;
    Result<std::wstring> biosVendor, biosVersion, biosReleaseDate;
    Result<std::wstring> baseBoardManufacturer, baseBoardProduct;
};

struct MachineRaw {
    Result<SmbiosTable> smbios;
    RegistryBiosKey registry;
    std::int64_t nowUnixMs = 0;  // For the BIOS age.
};

// A text value plus where it came from. `source` is empty when the value is unavailable.
struct SourcedText {
    Result<std::wstring> value;
    std::wstring source;
};

struct MachineIdentity {
    SourcedText manufacturer, model, boardManufacturer, boardModel, chassis;
    SourcedText biosVendor, biosVersion;
    SourcedText biosDate;             // Normalized to YYYY-MM-DD when the firmware date parses.
    Result<double> biosAgeYears;      // One decimal; unavailable with a reason, never guessed.
    Result<std::wstring> smbiosVersion;  // "3.4"
};

// One place a value may come from.
struct TextCandidate {
    std::wstring source;
    Result<std::wstring> text;
};

// First candidate that holds real text. Failures, blanks and OEM placeholders are skipped; if
// none qualifies the result is unavailable and the reason lists why each source was passed over.
SourcedText pickText(const std::vector<TextCandidate>& candidates);

// An optional SMBIOS field as a candidate ("field not present" becomes the reason).
TextCandidate smbiosCandidate(const std::wstring& source, const Result<SmbiosTable>& table,
                              const std::optional<std::wstring>& field);

MachineIdentity identifyMachine(const MachineRaw& raw);

// Years between `biosDate` and now, one decimal. Unavailable when the clock looks wrong
// (before 2020) or the BIOS date is in the future.
Result<double> biosAgeYears(const CalendarDate& biosDate, std::int64_t nowUnixMs);

}  // namespace pchc::overview
