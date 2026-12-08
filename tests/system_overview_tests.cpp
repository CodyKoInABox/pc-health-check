#include <algorithm>

#include "core/overview/system_overview.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::overview;

namespace {

// 2023-02-14 12:00 UTC.
constexpr std::int64_t kNow = (19402ll * 86400 + 12 * 3600) * 1000;

SystemRaw sampleRaw() {
    SystemRaw r;
    r.nowUnixMs = kNow;
    r.computerName = std::wstring(L"DESKTOP-TEST");
    r.os.productName = std::wstring(L"Windows 10 Pro");
    r.os.editionId = std::wstring(L"Professional");
    r.os.displayVersion = std::wstring(L"22H2");
    r.os.buildNumber = std::wstring(L"19045");
    r.os.ubr = std::int64_t{2604};
    r.os.installDateUnixS = std::int64_t{1696422896};
    r.uptimeMs = std::int64_t{(3ll * 86400 + 4 * 3600 + 5 * 60) * 1000};
    r.machine.registry.systemManufacturer = std::wstring(L"Contoso");
    r.machine.registry.systemProductName = std::wstring(L"Model 9000");
    r.machine.registry.biosVendor = std::wstring(L"Contoso BIOS");
    r.machine.registry.biosVersion = std::wstring(L"F.42");
    r.machine.registry.biosReleaseDate = std::wstring(L"08/16/2022");
    r.cpu.brand = std::wstring(L"Contoso Core 9");
    r.cpu.topology = CpuTopology{1, 8, 16, 0, 0};
    r.memory.status = MemoryStatus{17163091968ull, 8581545984ull, 50, 32ull << 30, 16ull << 30};
    r.firmwareMode = FirmwareMode::Uefi;
    r.uefiSecureBootEnabled = std::int64_t{1};
    r.tpm = TpmInfo{true, 2};
    return r;
}

const Component* find(const SystemOverview& o, std::wstring_view id) {
    for (const Component& c : o.components)
        if (c.id == id) return &c;
    return nullptr;
}

const Property* prop(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

const Finding* finding(const SystemOverview& o, std::wstring_view ruleId) {
    for (const Finding& f : o.findings)
        if (f.ruleId == ruleId) return &f;
    return nullptr;
}

}  // namespace

TEST_CASE("Secure Boot interpretation") {
    const Result<FirmwareMode> uefi = FirmwareMode::Uefi, bios = FirmwareMode::LegacyBios;
    const Result<FirmwareMode> unknownMode = Result<FirmwareMode>::fail(L"GetFirmwareType failed");
    const Result<std::int64_t> on = std::int64_t{1}, off = std::int64_t{0}, missing = Result<std::int64_t>::fail(L"does not exist");
    CHECK(interpretSecureBoot(uefi, on) && *interpretSecureBoot(uefi, on));
    CHECK(interpretSecureBoot(uefi, off) && !*interpretSecureBoot(uefi, off));
    CHECK(interpretSecureBoot(unknownMode, on) && *interpretSecureBoot(unknownMode, on));  // The value itself is evidence.
    const Result<bool> legacy = interpretSecureBoot(bios, missing);
    CHECK(!legacy && legacy.error().find(L"Not applicable") == 0);
    CHECK(!interpretSecureBoot(bios, on));  // Legacy BIOS wins: a stray value cannot enable Secure Boot there.
    const Result<bool> noState = interpretSecureBoot(uefi, missing);
    CHECK(!noState && noState.error().find(L"does not exist") != std::wstring::npos);
    CHECK(interpretSecureBoot(unknownMode, missing).error() == L"does not exist");
}

TEST_CASE("overview components carry facts under the rules engine's keys and categories") {
    const SystemOverview o = buildSystemOverview(sampleRaw());
    CHECK(o.components.size() == 6);
    for (const Component& c : o.components) CHECK(isOverviewComponent(c.id));

    const Component* os = find(o, L"system/os");
    CHECK(os && std::get<std::wstring>(prop(*os, L"os.build")->value) == L"19045.2604");
    CHECK(std::get<std::wstring>(prop(*os, L"os.last_boot")->value) == L"2023-02-11 07:55:00 UTC");
    CHECK(std::get<std::wstring>(prop(*os, L"os.uptime")->value) == L"3 d 4 h 5 min");
    CHECK(std::get<std::wstring>(prop(*os, L"os.install_date")->value) == L"2023-10-04 (UTC)");
    CHECK(isAvailable(prop(*os, L"os.name")->value));

    const Component* fw = find(o, L"system/firmware");
    CHECK(fw && fw->category == Category::Configuration);
    CHECK(std::get<double>(prop(*fw, L"bios.age_years")->value) == 0.5 && prop(*fw, L"bios.age_years")->unit == L"years");
    CHECK(std::get<std::wstring>(prop(*fw, L"firmware.mode")->value) == L"UEFI");

    const Component* sec = find(o, L"system/platform_security");
    CHECK(sec && sec->category == Category::Security);
    CHECK(std::get<bool>(prop(*sec, L"security.secure_boot")->value) == true);
    CHECK(std::get<std::wstring>(prop(*sec, L"security.tpm_version")->value) == L"2.0");

    const Component* mem = find(o, L"system/memory");
    CHECK(mem && std::get<double>(prop(*mem, L"memory.usable_gib")->value) == 16.0);
    CHECK(std::get<std::int64_t>(prop(*mem, L"memory.load_pct")->value) == 50);
    CHECK(!isAvailable(prop(*mem, L"memory.type")->value));  // No SMBIOS in this sample: unavailable, not guessed.
    CHECK(!prop(*find(o, L"system/cpu"), L"cpu.hybrid_layout"));  // Absent, not "unavailable", for a non-hybrid CPU.
}

TEST_CASE("every property has a source, and unavailable ones a reason") {
    for (const SystemRaw& raw : {sampleRaw(), SystemRaw{}}) {
        const SystemOverview o = buildSystemOverview(raw);
        for (const Component& c : o.components)
            for (const Property& p : c.properties) {
                CHECK(!p.source.empty());
                if (const auto* u = std::get_if<Unavailable>(&p.value)) CHECK(!u->reason.empty());
            }
    }
}

TEST_CASE("overview findings for a healthy sample") {
    const SystemOverview o = buildSystemOverview(sampleRaw());
    CHECK(o.findings.size() == 7);
    CHECK(finding(o, L"system.os")->title == L"Windows 10 Pro 22H2, build 19045.2604");
    CHECK(finding(o, L"system.uptime")->title == L"Running for 3 d 4 h 5 min, since 2023-02-11 07:55:00 UTC");
    CHECK(finding(o, L"system.machine")->title == L"Contoso Model 9000");
    CHECK(finding(o, L"system.firmware")->title == L"UEFI firmware, version F.42, dated 2022-08-16");
    CHECK(finding(o, L"system.tpm")->status == Status::Ok && finding(o, L"system.tpm")->title == L"TPM 2.0 is present");
    CHECK(finding(o, L"system.cpu")->title == L"Contoso Core 9, 8 cores, 16 threads");
    CHECK(finding(o, L"system.memory")->title == L"16.0 GiB usable");
    // Secure Boot and BIOS age are facts only: judging them is the rules engine's job.
    CHECK(!finding(o, L"security.secure-boot") && !finding(o, L"config.bios-age"));
    for (const Finding& f : o.findings) CHECK(!f.title.empty() && !f.explanation.empty() && !f.evidence.empty());
}

TEST_CASE("nothing readable: every finding is Unavailable with the reason, nothing invented") {
    const SystemOverview o = buildSystemOverview(SystemRaw{});
    CHECK(o.findings.size() == 7);
    for (const Finding& f : o.findings) {
        CHECK(f.status == Status::Unavailable);
        CHECK(f.explanation.find(L"not collected") != std::wstring::npos);
    }
    CHECK(o.components.size() == 6);
}

TEST_CASE("TPM absent is information, unreadable is unavailable") {
    SystemRaw raw = sampleRaw();
    raw.tpm = TpmInfo{false, 0};
    const SystemOverview none = buildSystemOverview(raw);
    CHECK(finding(none, L"system.tpm")->status == Status::Info);
    CHECK(!isAvailable(prop(*find(none, L"system/platform_security"), L"security.tpm_version")->value));
    CHECK(std::get<bool>(prop(*find(none, L"system/platform_security"), L"security.tpm_present")->value) == false);
    raw.tpm = Result<TpmInfo>::fail(L"TBS service not running");
    const SystemOverview unreadable = buildSystemOverview(raw);
    CHECK(finding(unreadable, L"system.tpm")->status == Status::Unavailable);
    CHECK(finding(unreadable, L"system.tpm")->explanation.find(L"TBS service not running") != std::wstring::npos);
}

TEST_CASE("legacy BIOS: Secure Boot is unavailable as 'not applicable'") {
    SystemRaw raw = sampleRaw();
    raw.firmwareMode = FirmwareMode::LegacyBios;
    raw.uefiSecureBootEnabled = Result<std::int64_t>::fail(L"does not exist");
    const SystemOverview o = buildSystemOverview(raw);
    const Property* sb = prop(*find(o, L"system/platform_security"), L"security.secure_boot");
    CHECK(!isAvailable(sb->value) && std::get<Unavailable>(sb->value).reason.find(L"Not applicable") == 0);
    CHECK(finding(o, L"system.firmware")->title.find(L"Legacy BIOS firmware") == 0);
}

TEST_CASE("partial data: the finding says what is missing and still reports the rest") {
    SystemRaw raw = sampleRaw();
    raw.machine.registry.systemProductName = Result<std::wstring>::fail(L"key missing");
    raw.memory.status = Result<MemoryStatus>::fail(L"API failed");
    raw.uptimeMs = Result<std::int64_t>::fail(L"clock error");
    const SystemOverview o = buildSystemOverview(raw);
    CHECK(finding(o, L"system.machine")->title == L"Contoso");
    CHECK(finding(o, L"system.machine")->explanation.find(L"Model unavailable") != std::wstring::npos);
    CHECK(finding(o, L"system.memory")->status == Status::Unavailable);
    CHECK(finding(o, L"system.uptime")->status == Status::Unavailable);
    CHECK(finding(o, L"system.os")->status == Status::Info);
}
