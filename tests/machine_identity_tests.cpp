#include "core/overview/machine_identity.h"
#include "core/cim.h"
#include "test_support.h"

#include <algorithm>

using namespace pchc;
using namespace pchc::overview;

namespace {

// Builds a decoded-ready SMBIOS structure: header, `fields` as bytes from offset 4, strings.
// Padded with zeros to the structure's spec minimum length, as real firmware does.
SmbiosStructure makeStructure(std::uint8_t type, std::vector<std::uint8_t> fields, std::vector<std::string> strings,
                              std::size_t minLength) {
    fields.resize(std::max(fields.size(), minLength - 4), 0);
    SmbiosStructure s;
    s.type = type;
    s.data = {type, static_cast<std::uint8_t>(4 + fields.size()), 0, 0};
    s.data.insert(s.data.end(), fields.begin(), fields.end());
    s.strings = std::move(strings);
    return s;
}

SmbiosTable sampleSmbios(const char* biosDate = "08/16/2022", const char* manufacturer = "Contoso Computers") {
    SmbiosTable t;
    t.majorVersion = 3;
    t.minorVersion = 4;
    // Type 0: vendor(1) version(2) startSeg(2) releaseDate(3).
    t.structures.push_back(makeStructure(0, {1, 2, 0, 0, 3, 0}, {"Contoso BIOS Ltd", "F.42", biosDate}, 0x12));
    // Type 1: manufacturer(1) product(2) version(3) serial(4) -- serial is never collected.
    t.structures.push_back(makeStructure(1, {1, 2, 3, 4}, {manufacturer, "Model 9000", "1.0", "SERIAL123"}, 0x1B));
    // Type 2: manufacturer(1) product(2).
    t.structures.push_back(makeStructure(2, {1, 2}, {"Contoso Boards", "CB-X570"}, 0x08));
    // Type 3: manufacturer(1) type(10 = Notebook).
    t.structures.push_back(makeStructure(3, {1, 10}, {"Contoso Computers"}, 0x15));
    return t;
}

// 2023-02-14 12:00 UTC.
constexpr std::int64_t kNow = (19402ll * 86400 + 12 * 3600) * 1000;

MachineRaw sampleRaw() {
    MachineRaw r;
    r.smbios = sampleSmbios();
    r.nowUnixMs = kNow;
    return r;
}

}  // namespace

TEST_CASE("pickText skips failures, blanks and placeholders and explains why") {
    const SourcedText picked = pickText({{L"A", Result<std::wstring>::fail(L"denied")},
                                         {L"B", std::wstring(L"  ")},
                                         {L"C", std::wstring(L"To Be Filled By O.E.M.")},
                                         {L"D", std::wstring(L"  Real Value ")}});
    CHECK(picked.value && *picked.value == L"Real Value" && picked.source == L"D");
    const SourcedText none = pickText({{L"A", Result<std::wstring>::fail(L"denied")}, {L"C", std::wstring(L"Default string")}});
    CHECK(!none.value && none.source.empty());
    CHECK(none.value.error().find(L"A: denied") != std::wstring::npos);
    CHECK(none.value.error().find(L"not filled in by the manufacturer") != std::wstring::npos);
    CHECK(!pickText({}).value);
}

TEST_CASE("machine identity from SMBIOS") {
    const MachineIdentity id = identifyMachine(sampleRaw());
    CHECK(id.manufacturer.value && *id.manufacturer.value == L"Contoso Computers");
    CHECK(id.manufacturer.source == L"SMBIOS system information");
    CHECK(*id.model.value == L"Model 9000" && *id.boardModel.value == L"CB-X570" && *id.boardManufacturer.value == L"Contoso Boards");
    CHECK(*id.biosVendor.value == L"Contoso BIOS Ltd" && *id.biosVersion.value == L"F.42");
    CHECK(id.chassis.value && *id.chassis.value == L"Notebook");
    CHECK(*id.smbiosVersion == L"3.4");
    CHECK(*id.biosDate.value == L"2022-08-16");
    CHECK(id.biosAgeYears && *id.biosAgeYears == 0.5);  // 181 days.
}

TEST_CASE("placeholders fall through to the registry copy, then to unavailable") {
    MachineRaw r = sampleRaw();
    r.smbios = sampleSmbios("08/16/2022", "To Be Filled By O.E.M.");
    r.registry.systemManufacturer = std::wstring(L"Registry Maker");
    const MachineIdentity viaRegistry = identifyMachine(r);
    CHECK(*viaRegistry.manufacturer.value == L"Registry Maker");
    CHECK(viaRegistry.manufacturer.source == L"Registry: HKLM\\HARDWARE\\DESCRIPTION\\System\\BIOS");
    r.registry.systemManufacturer = std::wstring(L"System manufacturer");
    const MachineIdentity none = identifyMachine(r);
    CHECK(!none.manufacturer.value);
    CHECK(none.manufacturer.value.error().find(L"placeholder") != std::wstring::npos);
}

TEST_CASE("SMBIOS unreadable: registry fills in what it has, the rest says why") {
    MachineRaw r;
    r.smbios = Result<SmbiosTable>::fail(L"GetSystemFirmwareTable failed: access denied");
    r.nowUnixMs = kNow;
    r.registry.systemProductName = std::wstring(L"Laptop 15");
    r.registry.biosReleaseDate = std::wstring(L"01/05/2021");
    const MachineIdentity id = identifyMachine(r);
    CHECK(*id.model.value == L"Laptop 15");
    CHECK(*id.biosDate.value == L"2021-01-05" && id.biosAgeYears && *id.biosAgeYears == 2.1);
    CHECK(!id.chassis.value && id.chassis.value.error().find(L"access denied") != std::wstring::npos);
    CHECK(!id.smbiosVersion && !id.boardModel.value);
}

TEST_CASE("BIOS age: odd dates are explained, never guessed") {
    MachineRaw r = sampleRaw();
    r.smbios = sampleSmbios("13/45/2022");
    MachineIdentity id = identifyMachine(r);
    CHECK(id.biosDate.value && *id.biosDate.value == L"13/45/2022");  // Firmware's own text, untouched.
    CHECK(!id.biosAgeYears && id.biosAgeYears.error().find(L"not in a recognised format") != std::wstring::npos);

    r.smbios = sampleSmbios("12/31/2030");
    CHECK(identifyMachine(r).biosAgeYears.error().find(L"in the future") != std::wstring::npos);

    r = sampleRaw();
    r.nowUnixMs = 0;
    CHECK(identifyMachine(r).biosAgeYears.error().find(L"before 2020") != std::wstring::npos);
}
