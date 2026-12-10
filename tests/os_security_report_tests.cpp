#include <cwchar>

#include "core/cim.h"
#include "core/os/labels.h"
#include "core/os/os_security_report.h"
#include "core/rules/facts.h"
#include "core/rules/rules.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::os;
namespace fact = pchc::rules::fact;

namespace {

constexpr std::int64_t kDay = 86'400'000;
const std::int64_t kNow = daysFromCivil(2026, 12, 1) * kDay;

OsSecurityInputs healthy() {
    OsSecurityInputs in;
    in.nowMs = kNow;
    in.restart = {false, false, false, false};
    CbsLogSummary cbs;
    cbs.lastSfc = SfcRun{L"2026-11-02 09:00:05", L"2026-11-02 09:20:00", true, false, 0, 0};
    cbs.lastDism = DismScan{L"2026-11-02 08:00:00", L"Detect only", 0, 0};
    in.cbs = cbs;
    in.update.serviceStart = std::int64_t{3};
    in.update.history = std::vector<UpdateHistoryEntry>{
        {kNow - 10 * kDay, L"2026-11 Cumulative Update for Windows 11", 1, 2},
        {kNow - 3 * kDay, L"Security Intelligence Update", 1, 4},
        {kNow - 40 * kDay, L"2026-10 Cumulative Update", 1, 2}};
    in.update.hotfixDays = std::vector<std::int64_t>{};
    in.antivirus = std::vector<AvProduct>{{L"Windows Defender", 0x61100}};
    DefenderStatus d;
    d.realtime = true;
    d.signatureAgeDays = 0;
    d.quickScanAgeDays = 0xFFFFFFFFll;
    d.runningMode = L"Normal";
    in.defender = d;
    in.firewall = {true, true, true};
    in.uac = UacValues{1, 5, 1};
    in.deviceGuard = DeviceGuardState{2, L"2", L"2"};
    in.smb1FeatureState = std::int64_t{2};
    in.bitLockerSource = L"Shell (System.Volume.BitLockerProtection)";
    in.bitlocker = std::vector<BitLockerVolume>{{L"C:", true, std::wstring(L"On")}, {L"D:", false, std::wstring(L"Off")}};
    in.activation = Activation{L"Windows(R), Professional edition", 1};
    in.restorePoints = Result<RestorePoints>::fail(L"Requires administrator");
    in.temp = {{L"user", L"C:\\Users\\a\\AppData\\Local\\Temp", std::uint64_t{300} << 20, 1200, false}};
    return in;
}

const Component* byId(const std::vector<Component>& cs, std::wstring_view id) {
    for (const Component& c : cs)
        if (c.id == id) return &c;
    return nullptr;
}
const Property* prop(const Component* c, std::wstring_view key) {
    if (!c) return nullptr;
    for (const Property& p : c->properties)
        if (p.key == key) return &p;
    return nullptr;
}
std::wstring textOf(const Component* c, std::wstring_view key) {
    const Property* p = prop(c, key);
    if (!p) return L"<missing>";
    if (const auto* u = std::get_if<Unavailable>(&p->value)) return L"N/A: " + u->reason;
    return formatValue(p->value);
}
Status statusOf(const std::vector<Finding>& fs, const wchar_t* id) {
    const Finding* f = test::find(fs, id);
    return f ? f->status : static_cast<Status>(255);
}

}  // namespace

TEST_CASE("os security report: a healthy PC gives OK and info findings only") {
    const auto cs = buildOsSecurityComponents(healthy());
    Report r;
    r.components = cs;
    const auto fs = rules::evaluateRules(r);
    CHECK(statusOf(fs, L"os.pending-reboot") == Status::Ok);
    CHECK(statusOf(fs, L"os.component-store") == Status::Ok);
    CHECK(statusOf(fs, L"os.sfc-result") == Status::Ok);
    CHECK(statusOf(fs, L"os.update-service") == Status::Ok);
    CHECK(statusOf(fs, L"os.update-age") == Status::Ok);
    CHECK(statusOf(fs, L"os.activation") == Status::Info);
    CHECK(statusOf(fs, L"security.antivirus") == Status::Ok);
    CHECK(statusOf(fs, L"security.defender") == Status::Ok);
    CHECK(statusOf(fs, L"security.defender-signatures") == Status::Ok);
    CHECK(statusOf(fs, L"security.firewall") == Status::Ok);
    CHECK(statusOf(fs, L"security.uac") == Status::Ok);
    CHECK(statusOf(fs, L"security.smb1") == Status::Ok);
    CHECK(statusOf(fs, L"security.memory-integrity") == Status::Ok);
    CHECK(statusOf(fs, L"security.bitlocker") == Status::Info);
    for (const Finding& f : fs) CHECK(f.status == Status::Ok || f.status == Status::Info);

    const Component* u = byId(cs, L"os/update");
    CHECK(textOf(u, L"os.last_update_date") == L"2026-11-21");
    CHECK(textOf(u, L"os.last_update_title") == L"2026-11 Cumulative Update for Windows 11");
    CHECK(textOf(u, fact::kOsDaysSinceLastUpdate) == L"10");
    CHECK(textOf(u, L"os.update_failures_30d") == L"1");
    CHECK(textOf(byId(cs, L"security/antivirus"), L"security.defender_quick_scan") == L"Never");
    CHECK(textOf(byId(cs, L"security/bitlocker"), fact::kSecBitLockerSystemDrive) == L"C: On");
    CHECK(textOf(byId(cs, L"os/restore"), L"os.restore_points") == L"N/A: Requires administrator");
    CHECK(byId(cs, L"os/temp_files") && byId(cs, L"os/temp_files")->category == Category::Configuration);
}

TEST_CASE("os security report: Defender updates do not hide late Windows updates") {
    // Real report: the newest history entry was that day's Defender definition update, so the PC
    // read "last successful update 0 days ago" although no Windows update was installed for months.
    OsSecurityInputs in = healthy();
    in.update.history = std::vector<UpdateHistoryEntry>{
        {kNow - 0 * kDay, L"Security Intelligence Update for Microsoft Defender Antivirus - KB2267602 (Version 1.465.33.0)", 1, 2},
        {kNow - 1 * kDay, L"Security Intelligence Update for Microsoft Defender Antivirus - KB2267602 (Version 1.465.30.0)", 1, 2},
        {kNow - 6 * kDay, L"Update for Microsoft Defender Antivirus antimalware platform - KB4052623 (Version 4.18.26110.5) - Current Channel (Staged)", 1, 2},
        {kNow - 400 * kDay, L"2025-10 Cumulative Update for Windows 10 Version 22H2 (KB5066791)", 1, 2}};
    Report r;
    r.components = buildOsSecurityComponents(in);
    const auto fs = rules::evaluateRules(r);
    const Component* u = byId(r.components, L"os/update");
    CHECK(textOf(u, fact::kOsDaysSinceLastUpdate) == L"400");
    CHECK(textOf(u, L"os.last_update_title") == L"2025-10 Cumulative Update for Windows 10 Version 22H2 (KB5066791)");
    CHECK(statusOf(fs, L"os.update-age") == Status::Possible);

    // Only definition updates in the history: nothing says when Windows itself was last updated.
    in.update.history = std::vector<UpdateHistoryEntry>{
        {kNow, L"Security Intelligence Update for Microsoft Defender Antivirus - KB2267602 (Version 1.465.33.0)", 1, 2}};
    Report only;
    only.components = buildOsSecurityComponents(in);
    const Component* u2 = byId(only.components, L"os/update");
    CHECK(textOf(u2, fact::kOsDaysSinceLastUpdate).rfind(L"N/A: ", 0) == 0);
    CHECK(textOf(u2, L"os.last_update_date") == L"<missing>");
    CHECK(statusOf(rules::evaluateRules(only), L"os.update-age") == Status::Unavailable);
}

TEST_CASE("os security report: problems become the right facts") {
    OsSecurityInputs in = healthy();
    in.restart.fileRenames = true;
    in.restart.computerRename = Result<bool>::fail(L"access denied");
    in.update.serviceStart = std::int64_t{4};
    in.update.history = Result<std::vector<UpdateHistoryEntry>>::fail(L"the Windows Update service is disabled");
    in.update.hotfixDays = std::vector<std::int64_t>{daysFromCivil(2026, 8, 1), daysFromCivil(2026, 9, 1)};
    in.antivirus = std::vector<AvProduct>{{L"Windows Defender", 0x60100}, {L"Avast Antivirus", 0x41000}};
    in.defender = Result<DefenderStatus>::fail(L"Invalid namespace");
    in.firewall.publicNetwork = false;
    in.uac = UacValues{1, 0, 0};
    in.deviceGuard = DeviceGuardState{0, L"", L""};
    in.smb1FeatureState = std::int64_t{1};
    const auto cs = buildOsSecurityComponents(in);
    Report r;
    r.components = cs;
    const auto fs = rules::evaluateRules(r);
    CHECK(statusOf(fs, L"os.pending-reboot") == Status::Possible);
    CHECK(textOf(byId(cs, L"os/restart"), L"os.restart.reasons").find(L"PendingFileRenameOperations") != std::wstring::npos);
    CHECK(statusOf(fs, L"os.update-service") == Status::Possible);
    CHECK(statusOf(fs, L"os.update-age") == Status::Possible);  // Hotfix fallback: 2026-09-01 is 91 days ago.
    CHECK(prop(byId(cs, L"os/update"), fact::kOsDaysSinceLastUpdate)->source.find(L"QuickFix") != std::wstring::npos);
    CHECK(statusOf(fs, L"security.antivirus") == Status::Ok);
    // Defender is not readable but Avast protects the PC: no "could not verify" for Defender.
    CHECK(statusOf(fs, L"security.defender") == static_cast<Status>(255));
    CHECK(textOf(byId(cs, L"security/antivirus"), L"security.defender_status") == L"N/A: Invalid namespace");
    CHECK(statusOf(fs, L"security.firewall") == Status::Possible);
    CHECK(statusOf(fs, L"security.uac") == Status::Possible);
    CHECK(statusOf(fs, L"security.memory-integrity") == Status::Info);
    CHECK(statusOf(fs, L"security.smb1") == Status::Possible);
}

TEST_CASE("os security report: unreadable sources say why") {
    OsSecurityInputs in;
    in.nowMs = kNow;
    in.cbs = Result<CbsLogSummary>::fail(L"Access is denied. (0x5)");
    const auto cs = buildOsSecurityComponents(in);
    CHECK(textOf(byId(cs, L"os/servicing"), fact::kOsComponentStoreCorrupt) == L"N/A: CBS.log could not be read: Access is denied. (0x5)");
    CHECK(textOf(byId(cs, L"os/restart"), fact::kOsPendingReboot).starts_with(L"N/A: The restart markers could not be read"));
    CHECK(textOf(byId(cs, L"os/update"), fact::kOsDaysSinceLastUpdate).starts_with(L"N/A: No last update date"));
    CHECK(textOf(byId(cs, L"security/antivirus"), fact::kSecDefenderRealtime) == L"N/A: not collected");
    CHECK(textOf(byId(cs, L"security/firewall"), fact::kSecFirewallAllProfiles) == L"N/A: not collected");
    CHECK(byId(cs, L"os/temp_files") == nullptr);

    CbsLogSummary empty;
    in.cbs = empty;
    const auto cs2 = buildOsSecurityComponents(in);
    CHECK(textOf(byId(cs2, L"os/servicing"), fact::kOsComponentStoreCorrupt).find(L"no DISM scan result") != std::wstring::npos);
    CHECK(textOf(byId(cs2, L"os/servicing"), L"os.sfc_note") == L"No System File Checker run in the current CBS.log");
}

TEST_CASE("os security report: Defender names") {
    CHECK(isMicrosoftDefender(L"Windows Defender"));
    CHECK(isMicrosoftDefender(L"Microsoft Defender Antivirus"));
    CHECK(!isMicrosoftDefender(L"Avast Antivirus"));
    CHECK(!isMicrosoftDefender(L"Defender Pro 2026"));
}

TEST_CASE("os labels: every property has a label") {
    OsSecurityInputs in = healthy();
    in.restart.servicing = true;
    in.restorePoints = RestorePoints{3, kNow - kDay, L"Windows Update"};
    for (const Component& c : buildOsSecurityComponents(in))
        for (const Property& p : c.properties) {
            const bool labelled = propertyLabel(p.key) != p.key;
            if (!labelled) std::wprintf(L"  unlabelled: %ls\n", p.key.c_str());
            CHECK(labelled);
        }
    CHECK(propertyLabel(L"security.antivirus.1") == L"Antivirus product 2");
    CHECK(propertyLabel(L"security.bitlocker.D:") == L"Drive D:");
    CHECK(propertyLabel(L"os.temp.windows") == L"Temp folder: windows");
}
