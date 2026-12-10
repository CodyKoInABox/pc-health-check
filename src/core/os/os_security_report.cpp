#include "core/os/os_security_report.h"

#include <algorithm>

#include "core/format.h"
#include "core/os/decode.h"
#include "core/rules/facts.h"
#include "core/text.h"

namespace pchc::os {
namespace {

namespace fact = rules::fact;

constexpr std::int64_t kDayMs = 86'400'000;
constexpr const wchar_t* kSrcRegistry = L"Registry";
constexpr const wchar_t* kSrcCbs = L"CBS.log";
constexpr const wchar_t* kSrcWua = L"Windows Update history";
constexpr const wchar_t* kSrcQfe = L"Installed hotfixes (Win32_QuickFixEngineering)";
constexpr const wchar_t* kSrcSecurityCenter = L"Windows Security Center";
constexpr const wchar_t* kSrcDefender = L"Defender status (MSFT_MpComputerStatus)";
constexpr const wchar_t* kSrcFirewall = L"Windows Firewall policy (INetFwPolicy2)";
constexpr const wchar_t* kSrcUac = L"UAC policy (registry)";
constexpr const wchar_t* kSrcDeviceGuard = L"Device Guard (Win32_DeviceGuard)";
constexpr const wchar_t* kSrcFeature = L"Optional features (Win32_OptionalFeature)";
constexpr const wchar_t* kSrcLicensing = L"Licensing (SoftwareLicensingProduct)";
constexpr const wchar_t* kSrcRestore = L"System Restore (SystemRestore)";
constexpr const wchar_t* kSrcFiles = L"File system";

struct Builder {
    Component c;
    Builder(const wchar_t* id, Category cat, const wchar_t* name) : c{id, cat, name, {}} {}
    void add(const wchar_t* key, Value v, const wchar_t* source, const wchar_t* unit = L"") {
        c.properties.push_back({key, std::move(v), unit, source});
    }
    void add(const std::wstring& key, Value v, const wchar_t* source, const wchar_t* unit = L"") {
        c.properties.push_back({key, std::move(v), unit, source});
    }
    template <class T>
    void fail(const wchar_t* key, const Result<T>& r, const wchar_t* source) {
        add(key, Value{Unavailable{r.error()}}, source);
    }
};

Value text(std::wstring s) { return Value{std::move(s)}; }
Value na(std::wstring reason) { return Value{Unavailable{std::move(reason)}}; }

Component restartComponent(const PendingRestart& r) {
    Builder b(L"os/restart", Category::OsIntegrity, L"Pending restart");
    struct Marker {
        const Result<bool>* value;
        const wchar_t* key;
        const wchar_t* reason;
    };
    const Marker markers[] = {
        {&r.servicing, L"os.restart.servicing", L"Windows servicing (CBS RebootPending)"},
        {&r.windowsUpdate, L"os.restart.windows_update", L"Windows Update (RebootRequired)"},
        {&r.fileRenames, L"os.restart.file_renames", L"Files waiting to be replaced (PendingFileRenameOperations)"},
        {&r.computerRename, L"os.restart.computer_rename", L"Computer rename"},
    };
    std::vector<std::wstring> reasons;
    for (const Marker& m : markers) {
        if (*m.value && **m.value) reasons.push_back(m.reason);
    }
    if (!reasons.empty()) b.add(fact::kOsPendingReboot, Value{true}, kSrcRegistry);
    else if (r.servicing && r.windowsUpdate) b.add(fact::kOsPendingReboot, Value{false}, kSrcRegistry);
    else
        b.add(fact::kOsPendingReboot,
              na(L"The restart markers could not be read: " + (r.servicing ? r.windowsUpdate.error() : r.servicing.error())),
              kSrcRegistry);
    if (!reasons.empty()) b.add(L"os.restart.reasons", text(join(reasons, L"; ")), kSrcRegistry);
    for (const Marker& m : markers)
        b.add(m.key, *m.value ? Value{**m.value} : na(m.value->error()), kSrcRegistry);
    return b.c;
}

Component servicingComponent(const Result<CbsLogSummary>& cbs) {
    Builder b(L"os/servicing", Category::OsIntegrity, L"Component store and system files");
    if (!cbs) {
        b.add(fact::kOsComponentStoreCorrupt, na(L"CBS.log could not be read: " + cbs.error()), kSrcCbs);
        b.add(fact::kOsSfcUnrepairedFiles, na(L"CBS.log could not be read: " + cbs.error()), kSrcCbs);
        return b.c;
    }
    if (const auto& d = cbs->lastDism) {
        b.add(fact::kOsComponentStoreCorrupt, Value{d->corruptNow()}, kSrcCbs);
        b.add(L"os.dism_last_scan", text(d->time + L" (local time), " + d->operation), kSrcCbs);
        b.add(L"os.dism_detected", Value{d->detected}, kSrcCbs);
        b.add(L"os.dism_repaired", Value{d->repaired}, kSrcCbs);
    } else {
        b.add(fact::kOsComponentStoreCorrupt,
              na(L"The current CBS.log has no DISM scan result (no recent DISM /ScanHealth or /RestoreHealth; this "
                 L"program does not run DISM)"),
              kSrcCbs);
    }
    if (const auto& s = cbs->lastSfc) {
        b.add(fact::kOsSfcLastRun, text(s->started + L" (local time)"), kSrcCbs);
        b.add(L"os.sfc_mode", text(s->verifyOnly ? L"Verify only" : L"Scan and repair"), kSrcCbs);
        b.add(fact::kOsSfcCompleted, Value{s->completed}, kSrcCbs);
        b.add(fact::kOsSfcRepairedFiles, Value{s->repaired}, kSrcCbs);
        b.add(fact::kOsSfcUnrepairedFiles, Value{s->unrepaired}, kSrcCbs);
    } else {
        b.add(L"os.sfc_note", text(L"No System File Checker run in the current CBS.log"), kSrcCbs);
    }
    return b.c;
}

std::wstring serviceStartName(std::int64_t v) {
    switch (v) {
        case 2: return L"Automatic";
        case 3: return L"Manual (default)";
        case 4: return L"Disabled";
        default: return L"Start type " + std::to_wstring(v);
    }
}

Component updateComponent(const UpdateReading& u, std::int64_t nowMs) {
    Builder b(L"os/update", Category::OsIntegrity, L"Windows Update");
    if (u.serviceStart) {
        b.add(L"os.update_service_start", text(serviceStartName(*u.serviceStart)), kSrcRegistry);
        b.add(fact::kOsUpdateServiceDisabled, Value{*u.serviceStart == 4}, kSrcRegistry);
    } else {
        b.fail(fact::kOsUpdateServiceDisabled, u.serviceStart, kSrcRegistry);
    }

    std::optional<std::int64_t> lastMs;
    std::wstring lastTitle;
    const wchar_t* source = kSrcWua;
    if (u.history) {
        std::int64_t failures = 0;
        for (const UpdateHistoryEntry& e : *u.history) {
            // Defender's daily definition updates are not Windows updates: see isDefenderDefinitionUpdate.
            const bool ok = e.operation == 1 && (e.resultCode == 2 || e.resultCode == 3) && !isDefenderDefinitionUpdate(e.title);
            if (ok && (!lastMs || e.dateMs > *lastMs)) {
                lastMs = e.dateMs;
                lastTitle = e.title;
            }
            if (e.operation == 1 && (e.resultCode == 4 || e.resultCode == 5) && nowMs - e.dateMs <= 30 * kDayMs) ++failures;
        }
        b.add(L"os.update_history_entries", Value{static_cast<std::int64_t>(u.history->size())}, kSrcWua);
        b.add(L"os.update_failures_30d", Value{failures}, kSrcWua);
    }
    if (!lastMs && u.hotfixDays && !u.hotfixDays->empty()) {
        lastMs = *std::max_element(u.hotfixDays->begin(), u.hotfixDays->end()) * kDayMs;
        source = kSrcQfe;
    }
    if (lastMs) {
        b.add(L"os.last_update_date", text(formatUtcDate(*lastMs)), source);
        if (!lastTitle.empty()) b.add(L"os.last_update_title", text(lastTitle), source);
        b.add(fact::kOsDaysSinceLastUpdate, Value{std::max<std::int64_t>(0, (nowMs - *lastMs) / kDayMs)}, source, L"days");
    } else {
        std::wstring why;
        if (!u.history) why = L"update history: " + u.history.error();
        else why = L"the update history lists no successful installation besides Microsoft Defender definition updates";
        if (!u.hotfixDays) why += L"; hotfix list: " + u.hotfixDays.error();
        else if (u.hotfixDays->empty()) why += L"; no hotfix has an install date";
        b.add(fact::kOsDaysSinceLastUpdate, na(L"No last update date (" + why + L")"), kSrcWua);
    }
    return b.c;
}

Component activationComponent(const Result<Activation>& a) {
    Builder b(L"os/activation", Category::OsIntegrity, L"Windows activation");
    if (!a) {
        b.fail(fact::kOsActivated, a, kSrcLicensing);
        return b.c;
    }
    if (!a->name.empty()) b.add(L"os.license_name", text(a->name), kSrcLicensing);
    b.add(fact::kOsActivationStatus, text(licenseStatusName(a->licenseStatus)), kSrcLicensing);
    b.add(fact::kOsActivated, Value{a->licenseStatus == 1}, kSrcLicensing);
    return b.c;
}

Component restoreComponent(const Result<RestorePoints>& r) {
    Builder b(L"os/restore", Category::OsIntegrity, L"System Restore");
    if (!r) {
        b.fail(L"os.restore_points", r, kSrcRestore);
        return b.c;
    }
    b.add(L"os.restore_points", Value{r->count}, kSrcRestore);
    if (r->latestMs) b.add(L"os.restore_latest", text(formatUtc(*r->latestMs)), kSrcRestore);
    if (!r->latestDescription.empty()) b.add(L"os.restore_latest_description", text(r->latestDescription), kSrcRestore);
    return b.c;
}

Component tempComponent(const std::vector<TempFolder>& folders) {
    Builder b(L"os/temp_files", Category::Configuration, L"Temporary files");
    for (const TempFolder& t : folders) {
        const std::wstring key = L"os.temp." + t.label;
        if (!t.bytes) {
            b.add(key, na(t.bytes.error()), kSrcFiles);
            continue;
        }
        const std::int64_t mb = static_cast<std::int64_t>(*t.bytes / (1024 * 1024));
        std::wstring v = (t.capped ? L"at least " : L"") + std::to_wstring(mb) + L" MB in " + std::to_wstring(t.files) +
                         L" file(s)";
        b.add(key, text(v), kSrcFiles);
    }
    return b.c;
}

Component antivirusComponent(const OsSecurityInputs& in) {
    Builder b(L"security/antivirus", Category::Security, L"Antivirus");
    bool thirdPartyActive = false;
    if (in.antivirus) {
        bool any = false, current = true;
        std::int64_t n = 0;
        for (const AvProduct& p : *in.antivirus) {
            const AvState s = decodeAvProductState(p.productState);
            b.add(L"security.antivirus." + std::to_wstring(n++),
                  text(p.name + L": " + (s.enabled ? L"on" : L"off") + (s.enabled ? (s.upToDate ? L", up to date" : L", out of date") : L"")),
                  kSrcSecurityCenter);
            if (s.enabled) {
                any = true;
                current = current && s.upToDate;
                if (!isMicrosoftDefender(p.name)) thirdPartyActive = true;
            }
        }
        b.add(fact::kSecAntivirusActive, Value{any}, kSrcSecurityCenter);
        if (any) b.add(fact::kSecAntivirusUpToDate, Value{current}, kSrcSecurityCenter);
        b.add(fact::kSecThirdPartyAntivirusActive, Value{thirdPartyActive}, kSrcSecurityCenter);
    } else {
        b.fail(fact::kSecAntivirusActive, in.antivirus, kSrcSecurityCenter);
    }

    if (in.defender) {
        const DefenderStatus& d = *in.defender;
        if (!d.runningMode.empty()) b.add(L"security.defender_mode", text(d.runningMode), kSrcDefender);
        b.add(fact::kSecDefenderRealtime, d.realtime ? Value{*d.realtime} : na(L"Defender did not report it"), kSrcDefender);
        if (d.antivirusEnabled) b.add(L"security.defender_antivirus_enabled", Value{*d.antivirusEnabled}, kSrcDefender);
        if (d.tamperProtected) b.add(L"security.defender_tamper_protection", Value{*d.tamperProtected}, kSrcDefender);
        if (!d.signatureVersion.empty()) b.add(L"security.defender_signature_version", text(d.signatureVersion), kSrcDefender);
        if (d.signatureAgeDays) b.add(fact::kSecDefenderSignatureAgeDays, Value{*d.signatureAgeDays}, kSrcDefender, L"days");
        auto scan = [&](const wchar_t* key, const std::optional<std::int64_t>& age) {
            if (!age) return;
            // 4294967295 (UINT32_MAX) means "never".
            b.add(key, *age >= 0xFFFFFFFFll ? text(L"Never") : text(std::to_wstring(*age) + L" day(s) ago"), kSrcDefender);
        };
        scan(L"security.defender_quick_scan", d.quickScanAgeDays);
        scan(L"security.defender_full_scan", d.fullScanAgeDays);
    } else if (thirdPartyActive) {
        b.add(L"security.defender_status", na(in.defender.error()), kSrcDefender);  // Display only.
    } else {
        b.fail(fact::kSecDefenderRealtime, in.defender, kSrcDefender);
    }
    return b.c;
}

Component firewallComponent(const FirewallProfiles& f) {
    Builder b(L"security/firewall", Category::Security, L"Windows Firewall");
    const std::pair<const Result<bool>*, const wchar_t*> profiles[] = {
        {&f.domain, L"security.firewall_domain"}, {&f.privateNetwork, L"security.firewall_private"},
        {&f.publicNetwork, L"security.firewall_public"}};
    bool allRead = true, anyOff = false;
    std::wstring firstError;
    for (const auto& [r, key] : profiles) {
        b.add(key, *r ? Value{**r} : na(r->error()), kSrcFirewall);
        if (!*r) {
            allRead = false;
            if (firstError.empty()) firstError = r->error();
        } else if (!**r) {
            anyOff = true;
        }
    }
    if (anyOff) b.add(fact::kSecFirewallAllProfiles, Value{false}, kSrcFirewall);
    else if (allRead) b.add(fact::kSecFirewallAllProfiles, Value{true}, kSrcFirewall);
    else b.add(fact::kSecFirewallAllProfiles, na(firstError), kSrcFirewall);
    return b.c;
}

Component uacComponent(const Result<UacValues>& u) {
    Builder b(L"security/uac", Category::Security, L"User Account Control");
    if (!u) {
        b.fail(fact::kSecUacEnabled, u, kSrcUac);
        return b.c;
    }
    const UacLevel level = decodeUac(u->enableLua, u->consentPromptAdmin, u->promptOnSecureDesktop);
    b.add(L"security.uac_level", text(level.description), kSrcUac);
    b.add(fact::kSecUacEnabled, Value{level.enabled}, kSrcUac);
    b.add(fact::kSecUacPrompts, Value{level.prompts}, kSrcUac);
    return b.c;
}

Component coreIsolationComponent(const Result<DeviceGuardState>& g) {
    Builder b(L"security/core_isolation", Category::Security, L"Core isolation");
    if (!g) {
        b.fail(fact::kSecMemoryIntegrity, g, kSrcDeviceGuard);
        return b.c;
    }
    if (g->vbsStatus) b.add(L"security.vbs_status", text(vbsStatusName(*g->vbsStatus)), kSrcDeviceGuard);
    b.add(fact::kSecMemoryIntegrity, Value{deviceGuardHasService(g->servicesRunning, 2)}, kSrcDeviceGuard);
    b.add(L"security.memory_integrity_configured", Value{deviceGuardHasService(g->servicesConfigured, 2)}, kSrcDeviceGuard);
    return b.c;
}

Component smb1Component(const Result<std::int64_t>& state) {
    Builder b(L"security/smb1", Category::Security, L"SMBv1 file sharing");
    if (!state) {
        b.fail(fact::kSecSmb1Enabled, state, kSrcFeature);
        return b.c;
    }
    b.add(L"security.smb1_feature", text(optionalFeatureStateName(*state)), kSrcFeature);
    if (*state == 1 || *state == 2 || *state == 3) b.add(fact::kSecSmb1Enabled, Value{*state == 1}, kSrcFeature);
    else b.add(fact::kSecSmb1Enabled, na(L"Windows reports the SMB 1.0 feature state as unknown"), kSrcFeature);
    return b.c;
}

Component bitLockerComponent(const OsSecurityInputs& in) {
    Builder b(L"security/bitlocker", Category::Security, L"BitLocker drive encryption");
    const wchar_t* src = in.bitLockerSource.empty() ? L"BitLocker" : in.bitLockerSource.c_str();
    if (!in.bitlocker) {
        b.add(fact::kSecBitLockerSystemDrive, na(in.bitlocker.error()), src);
        return b.c;
    }
    bool sawSystem = false;
    for (const BitLockerVolume& v : *in.bitlocker) {
        b.add(L"security.bitlocker." + v.drive, v.status ? text(*v.status) : na(v.status.error()), src);
        if (v.systemDrive) {
            sawSystem = true;
            b.add(fact::kSecBitLockerSystemDrive, v.status ? text(v.drive + L" " + *v.status) : na(v.status.error()), src);
        }
    }
    if (!sawSystem) b.add(fact::kSecBitLockerSystemDrive, na(L"The Windows drive was not in the volume list"), src);
    return b.c;
}

}  // namespace

bool isMicrosoftDefender(std::wstring_view name) {
    auto has = [&](std::wstring_view w) {
        for (std::size_t i = 0; i + w.size() <= name.size(); ++i)
            if (equalsNoCase(name.substr(i, w.size()), w)) return true;
        return false;
    };
    return has(L"Defender") && (has(L"Windows") || has(L"Microsoft"));
}

std::vector<Component> buildOsSecurityComponents(const OsSecurityInputs& in) {
    std::vector<Component> out;
    out.push_back(restartComponent(in.restart));
    out.push_back(servicingComponent(in.cbs));
    out.push_back(updateComponent(in.update, in.nowMs));
    out.push_back(activationComponent(in.activation));
    out.push_back(restoreComponent(in.restorePoints));
    out.push_back(antivirusComponent(in));
    out.push_back(firewallComponent(in.firewall));
    out.push_back(uacComponent(in.uac));
    out.push_back(coreIsolationComponent(in.deviceGuard));
    out.push_back(smb1Component(in.smb1FeatureState));
    out.push_back(bitLockerComponent(in));
    if (!in.temp.empty()) out.push_back(tempComponent(in.temp));
    return out;
}

}  // namespace pchc::os
