// The overview's facts must be readable by the rules engine: right keys, categories and types.
#include "core/overview/system_overview.h"
#include "core/rules/rules.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::overview;

namespace {

constexpr std::int64_t kNow = (19402ll * 86400 + 12 * 3600) * 1000;  // 2023-02-14

SmbiosStructure dimm(std::uint16_t rated, std::uint16_t configured) {
    SmbiosStructure s;
    s.type = 17;
    s.data.assign(0x5C, 0);
    s.data[0] = 17;
    s.data[1] = 0x5C;
    auto u16 = [&](std::size_t o, std::uint16_t v) {
        s.data[o] = static_cast<std::uint8_t>(v & 0xFF);
        s.data[o + 1] = static_cast<std::uint8_t>(v >> 8);
    };
    u16(0x08, 64);
    u16(0x0A, 64);
    u16(0x0C, 8192);
    s.data[0x0E] = 0x09;
    s.data[0x12] = 0x1A;
    u16(0x15, rated);
    u16(0x20, configured);
    s.strings = {"DIMM_A1"};
    s.data[0x10] = 1;
    return s;
}

SystemRaw rawWith(std::uint16_t rated, std::uint16_t configured) {
    SystemRaw r;
    r.nowUnixMs = kNow;
    r.machine.registry.biosReleaseDate = std::wstring(L"03/05/2015");
    r.firmwareMode = FirmwareMode::Uefi;
    r.uefiSecureBootEnabled = std::int64_t{0};
    r.memory.status = MemoryStatus{16ull << 30, 8ull << 30, 50, 20ull << 30, 2ull << 30};  // 90 % committed.
    SmbiosTable t;
    t.majorVersion = 3;
    t.minorVersion = 3;
    t.structures = {dimm(rated, configured), dimm(rated, configured)};
    r.memory.smbios = t;
    return r;
}

Report reportOf(const SystemRaw& raw) {
    Report report;
    report.components = buildSystemOverview(raw).components;
    return report;
}

const Finding* find(const std::vector<Finding>& list, std::wstring_view id) {
    for (const Finding& f : list)
        if (f.ruleId == id) return &f;
    return nullptr;
}

}  // namespace

TEST_CASE("the rules engine turns the overview's facts into findings") {
    const auto findings = rules::evaluateRules(reportOf(rawWith(3200, 2133)));
    const Finding* secureBoot = find(findings, L"security.secure-boot");
    CHECK(secureBoot && secureBoot->status == Status::Possible);  // UEFI with Secure Boot off.
    const Finding* age = find(findings, L"config.bios-age");
    CHECK(age && age->status == Status::Info && age->title.find(L"7.9 years") != std::wstring::npos);
    const Finding* speed = find(findings, L"memory.speed-below-rated");
    CHECK(speed && speed->status == Status::Possible && speed->title.find(L"2133") != std::wstring::npos);
    const Finding* commit = find(findings, L"memory.commit");
    CHECK(commit && commit->status == Status::Possible);
}

TEST_CASE("healthy facts give Ok findings, unreadable facts give 'could not verify'") {
    SystemRaw ok = rawWith(3200, 3200);
    ok.uefiSecureBootEnabled = std::int64_t{1};
    ok.memory.status = MemoryStatus{16ull << 30, 8ull << 30, 50, 40ull << 30, 30ull << 30};
    const auto good = rules::evaluateRules(reportOf(ok));
    CHECK(find(good, L"security.secure-boot")->status == Status::Ok);
    CHECK(find(good, L"memory.speed-below-rated")->status == Status::Ok);
    // Real PC: "rated speed (2400 MHz)" on an XMP kit; the units are MT/s and the claim is narrower now.
    CHECK(find(good, L"memory.speed-below-rated")->title == L"Memory runs at the speed its modules report (3200 MT/s)");
    CHECK(find(good, L"memory.commit")->status == Status::Ok);

    SystemRaw legacy = rawWith(3200, 3200);
    legacy.firmwareMode = FirmwareMode::LegacyBios;
    legacy.uefiSecureBootEnabled = Result<std::int64_t>::fail(L"does not exist");
    legacy.machine.registry.biosReleaseDate = Result<std::wstring>::fail(L"key missing");
    const auto unknown = rules::evaluateRules(reportOf(legacy));
    const Finding* secureBoot = find(unknown, L"security.secure-boot");
    CHECK(secureBoot && secureBoot->status == Status::Unavailable && secureBoot->explanation.find(L"Not applicable") != std::wstring::npos);
    const Finding* age = find(unknown, L"config.bios-age");
    CHECK(age && age->status == Status::Unavailable);
}
