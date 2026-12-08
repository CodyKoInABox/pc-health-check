#include "core/overview/machine_identity.h"

#include <cmath>

#include "core/cim.h"
#include "core/format.h"
#include "core/text.h"

namespace pchc::overview {
namespace {

constexpr wchar_t kSmbiosSystem[] = L"SMBIOS system information";
constexpr wchar_t kSmbiosBios[] = L"SMBIOS BIOS information";
constexpr wchar_t kSmbiosBoard[] = L"SMBIOS baseboard information";
constexpr wchar_t kSmbiosChassis[] = L"SMBIOS chassis information";
constexpr wchar_t kRegBios[] = L"Registry: HKLM\\HARDWARE\\DESCRIPTION\\System\\BIOS";

// The first decodable structure of a type, or nothing when SMBIOS is unreadable/lacks it.
template <class Decoded, class Decode>
std::optional<Decoded> firstOf(const Result<SmbiosTable>& table, std::uint8_t type, Decode decode) {
    if (!table) return std::nullopt;
    for (const SmbiosStructure* s : table->ofType(type))
        if (auto d = decode(*s)) return d;
    return std::nullopt;
}

std::wstring missingStructure(const Result<SmbiosTable>& table, const wchar_t* what) {
    return table ? std::wstring(what) + L" structure not present in the SMBIOS table" : table.error();
}

}  // namespace

SourcedText pickText(const std::vector<TextCandidate>& candidates) {
    std::wstring why;
    for (const TextCandidate& c : candidates) {
        std::wstring reason;
        if (!c.text) {
            reason = c.text.error();
        } else {
            const std::wstring_view t = trim(c.text.value());
            if (t.empty()) reason = L"empty";
            else if (isOemPlaceholder(t)) reason = L"placeholder text \"" + std::wstring(t) + L"\" (not filled in by the manufacturer)";
            else return SourcedText{std::wstring(t), c.source};
        }
        if (!why.empty()) why += L"; ";
        why += c.source + L": " + reason;
    }
    return SourcedText{Result<std::wstring>::fail(why.empty() ? L"no source available" : why), L""};
}

TextCandidate smbiosCandidate(const std::wstring& source, const Result<SmbiosTable>& table,
                              const std::optional<std::wstring>& field) {
    if (!table) return {source, Result<std::wstring>::fail(table.error())};
    if (!field) return {source, Result<std::wstring>::fail(L"field not reported by the firmware")};
    return {source, *field};
}

Result<double> biosAgeYears(const CalendarDate& d, std::int64_t nowUnixMs) {
    constexpr std::int64_t kYear2020Ms = 1577836800000ll;
    if (nowUnixMs < kYear2020Ms) return Result<double>::fail(L"the system clock reads before 2020, so an age cannot be computed");
    const std::int64_t nowDays = (nowUnixMs / 1000) / 86400;
    const std::int64_t biosDays = daysFromCivil(d.year, d.month, d.day);
    if (biosDays > nowDays) return Result<double>::fail(L"the BIOS date is in the future (wrong clock or wrong firmware date)");
    return std::round(static_cast<double>(nowDays - biosDays) / 365.2425 * 10.0) / 10.0;
}

MachineIdentity identifyMachine(const MachineRaw& raw) {
    MachineIdentity id;
    const auto bios = firstOf<SmbiosBios>(raw.smbios, 0, [](const SmbiosStructure& s) { return decodeBios(s); });
    const auto system = firstOf<SmbiosSystem>(raw.smbios, 1, [&](const SmbiosStructure& s) { return decodeSystem(s, *raw.smbios); });
    const auto board = firstOf<SmbiosBaseboard>(raw.smbios, 2, [](const SmbiosStructure& s) { return decodeBaseboard(s); });
    const auto chassis = firstOf<SmbiosChassis>(raw.smbios, 3, [](const SmbiosStructure& s) { return decodeChassis(s); });

    auto fromSmbios = [&](const wchar_t* source, bool present, const wchar_t* what,
                          const std::optional<std::wstring>& field) {
        if (!present) return TextCandidate{source, Result<std::wstring>::fail(missingStructure(raw.smbios, what))};
        return smbiosCandidate(source, raw.smbios, field);
    };
    auto reg = [](const Result<std::wstring>& v) { return TextCandidate{kRegBios, v}; };
    const RegistryBiosKey& r = raw.registry;

    id.manufacturer = pickText({fromSmbios(kSmbiosSystem, system.has_value(), L"System information", system ? system->manufacturer : std::nullopt),
                                reg(r.systemManufacturer)});
    id.model = pickText({fromSmbios(kSmbiosSystem, system.has_value(), L"System information", system ? system->product : std::nullopt),
                         reg(r.systemProductName)});
    id.boardManufacturer = pickText({fromSmbios(kSmbiosBoard, board.has_value(), L"Baseboard information", board ? board->manufacturer : std::nullopt),
                                     reg(r.baseBoardManufacturer)});
    id.boardModel = pickText({fromSmbios(kSmbiosBoard, board.has_value(), L"Baseboard information", board ? board->product : std::nullopt),
                              reg(r.baseBoardProduct)});
    id.biosVendor = pickText({fromSmbios(kSmbiosBios, bios.has_value(), L"BIOS information", bios ? bios->vendor : std::nullopt),
                              reg(r.biosVendor)});
    id.biosVersion = pickText({fromSmbios(kSmbiosBios, bios.has_value(), L"BIOS information", bios ? bios->version : std::nullopt),
                               reg(r.biosVersion)});
    id.chassis = pickText({chassis ? TextCandidate{kSmbiosChassis, chassis->typeName}
                                   : TextCandidate{kSmbiosChassis, Result<std::wstring>::fail(missingStructure(raw.smbios, L"Chassis information"))}});

    // BIOS date: normalize to YYYY-MM-DD when it parses, keep the firmware's text when not.
    id.biosDate = pickText({fromSmbios(kSmbiosBios, bios.has_value(), L"BIOS information", bios ? bios->releaseDate : std::nullopt),
                            reg(r.biosReleaseDate)});
    id.biosAgeYears = Result<double>::fail(id.biosDate.value.error());
    if (id.biosDate.value) {
        if (const auto date = parseBiosReleaseDate(id.biosDate.value.value())) {
            auto two = [](int v) { return (v < 10 ? std::wstring(L"0") : std::wstring()) + std::to_wstring(v); };
            id.biosDate.value = std::to_wstring(date->year) + L"-" + two(date->month) + L"-" + two(date->day);
            id.biosAgeYears = biosAgeYears(*date, raw.nowUnixMs);
        } else {
            id.biosAgeYears = Result<double>::fail(L"the firmware date \"" + id.biosDate.value.value() + L"\" is not in a recognised format");
        }
    }

    id.smbiosVersion = raw.smbios ? Result<std::wstring>(std::to_wstring(raw.smbios->majorVersion) + L"." + std::to_wstring(raw.smbios->minorVersion))
                                  : Result<std::wstring>::fail(raw.smbios.error());
    return id;
}

}  // namespace pchc::overview
