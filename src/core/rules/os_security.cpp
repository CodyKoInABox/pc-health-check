#include "core/rules/os_security.h"

#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

constexpr Category Os = Category::OsIntegrity;
constexpr Category Sec = Category::Security;

constexpr RuleInfo kRules[] = {
    {L"os.sfc-result", Os, L"Last System File Checker result",
     L"os.sfc_unrepaired_files, os.sfc_repaired_files, os.sfc_completed, os.sfc_last_run",
     L"Files it could not repair = possible; repaired files = info", L"sfc [SR] lines in CBS.log (a run that already happened)"},
    {L"os.update-service", Os, L"Windows Update service", L"os.update_service_disabled", L"Disabled = possible",
     L"wuauserv service start type"},
    {L"os.update-age", Os, L"Time since the last successful update", L"os.days_since_last_update",
     L">= 60 days = possible", L"Heuristic; Windows Update history (monthly quality updates)"},
    {L"os.activation", Os, L"Windows activation", L"os.activated, os.activation_status", L"Shown for information only",
     L"Windows licensing status (SoftwareLicensingProduct)"},
    {L"security.antivirus", Sec, L"Antivirus protection", L"security.antivirus_active, security.antivirus_up_to_date",
     L"No enabled antivirus = possible; enabled but out of date = possible",
     L"Windows Security Center product list (state decoding is not documented by Microsoft)"},
    {L"security.defender-signatures", Sec, L"Microsoft Defender signature age",
     L"security.defender_signature_age_days, security.defender_realtime", L">= 7 days old while Defender is active = possible",
     L"Heuristic; Defender status (MSFT_MpComputerStatus)"},
    {L"security.uac", Sec, L"User Account Control", L"security.uac_enabled, security.uac_prompts",
     L"Off or never notify = possible", L"UAC policy values (EnableLUA, ConsentPromptBehaviorAdmin)"},
    {L"security.smb1", Sec, L"SMBv1 file sharing protocol", L"security.smb1_enabled", L"Enabled = possible",
     L"Microsoft has deprecated SMBv1 (WannaCry used it); optional feature state"},
    {L"security.memory-integrity", Sec, L"Core isolation memory integrity", L"security.memory_integrity",
     L"Off = information", L"Device Guard status (hypervisor-enforced code integrity)"},
    {L"security.bitlocker", Sec, L"BitLocker on the Windows drive", L"security.bitlocker_system_drive",
     L"Shown for information only", L"BitLocker status of the system drive"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

void sfcResult(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"os.sfc-result");
    const auto bad = f.number(fact::kOsSfcUnrepairedFiles);
    if (noteUnavailable(bad, r, c, L"the last System File Checker result", out) || !bad.present()) return;
    const auto fixed = f.number(fact::kOsSfcRepairedFiles);
    const auto done = f.flag(fact::kOsSfcCompleted);
    const auto when = f.text(fact::kOsSfcLastRun);
    const std::wstring at = when.present() ? L" (" + when.value + L")" : L"";
    FindingParts p;
    p.evidence = evidenceFrom({bad.property, fixed.property, done.property, when.property});
    if (bad.value > 0) {
        p.status = Status::Possible;
        p.title = L"The last System File Checker run found " + num(bad.value) + L" file(s) it could not repair" + at;
        p.explanation = L"sfc found damaged Windows files and could not restore them from the component store at that "
                        L"time. They may have been fixed since by updates or a later repair.";
        p.recommendation = L"From an administrator command prompt, run DISM /Online /Cleanup-Image /RestoreHealth and "
                           L"then sfc /scannow again. This program never runs repairs by itself.";
    } else if (fixed.present() && fixed.value > 0) {
        p.status = Status::Info;
        p.title = L"The last System File Checker run repaired " + num(fixed.value) + L" file(s)" + at;
        p.explanation = L"sfc found damaged Windows files and restored them.";
    } else if (done.present() && !done.value) {
        p.status = Status::Info;
        p.title = L"The last System File Checker run did not finish" + at;
        p.explanation = L"The log has no completion line for that run, so its result is unknown.";
    } else {
        p.status = Status::Ok;
        p.title = L"The last System File Checker run found no damaged files" + at;
        p.explanation = L"Read from CBS.log, which only keeps recent servicing history.";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void updateService(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"os.update-service");
    const auto v = f.flag(fact::kOsUpdateServiceDisabled);
    if (noteUnavailable(v, r, c, L"the Windows Update service", out) || !v.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({v.property});
    if (v.value) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Security, Tag::Misconfiguration};
        p.title = L"The Windows Update service is disabled";
        p.explanation = L"With the service disabled, Windows cannot install security fixes. Some \"debloat\" tools "
                        L"disable it on purpose.";
        p.recommendation = L"Set the Windows Update service back to Manual (the default) in services.msc.";
    } else {
        p.status = Status::Ok;
        p.title = L"The Windows Update service is not disabled";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void updateAge(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"os.update-age");
    const auto days = f.number(fact::kOsDaysSinceLastUpdate);
    if (noteUnavailable(days, r, c, L"when Windows last installed an update", out) || !days.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({days.property});
    if (days.value >= threshold::kDaysWithoutUpdatesPossible) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Security, Tag::Maintenance};
        p.title = L"No update has been installed successfully for " + num(days.value) + L" days";
        p.explanation = L"Windows normally installs quality updates every month, so security fixes are probably "
                        L"missing. Updates may also be failing or paused.";
        p.recommendation = L"Open Settings > Windows Update and check for updates or errors.";
    } else {
        p.status = Status::Ok;
        p.title = L"The last successful update was " + num(days.value) + L" day(s) ago";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void activation(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"os.activation");
    const auto ok = f.flag(fact::kOsActivated);
    if (noteUnavailable(ok, r, c, L"the Windows activation state", out) || !ok.present()) return;
    const auto status = f.text(fact::kOsActivationStatus);
    FindingParts p;
    p.status = Status::Info;
    p.evidence = evidenceFrom({ok.property, status.property});
    p.title = ok.value ? L"Windows is activated" : L"Windows is not activated" + (status.present() ? L" (" + status.value + L")" : L"");
    p.explanation = L"Shown for information. Activation does not affect health or security updates.";
    out.push_back(makeFinding(r, c, std::move(p)));
}

void antivirus(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"security.antivirus");
    const auto active = f.flag(fact::kSecAntivirusActive);
    if (noteUnavailable(active, r, c, L"the antivirus products registered with Windows", out) || !active.present()) return;
    const auto current = f.flag(fact::kSecAntivirusUpToDate);
    FindingParts p;
    p.tags = TagSet{Tag::Security};
    p.evidence = evidenceFrom({active.property, current.property});
    if (!active.value) {
        p.status = Status::Possible;
        p.title = L"No antivirus product is switched on";
        p.explanation = L"Windows Security reports no enabled antivirus. A product that does not register with "
                        L"Windows Security would not be seen here.";
        p.recommendation = L"Open Windows Security > Virus & threat protection and turn protection on.";
    } else if (current.present() && !current.value) {
        p.status = Status::Possible;
        p.title = L"The active antivirus reports out-of-date definitions";
        p.explanation = L"Old definitions miss recent threats.";
        p.recommendation = L"Update the antivirus definitions (Windows Update updates Defender's).";
    } else {
        p.status = Status::Ok;
        p.title = L"An antivirus product is on and up to date";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void defenderSignatures(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"security.defender-signatures");
    const auto age = f.number(fact::kSecDefenderSignatureAgeDays);
    const auto realtime = f.flag(fact::kSecDefenderRealtime);
    if (!realtime.present() || !realtime.value) return;  // Only judged while Defender protects the PC.
    if (noteUnavailable(age, r, c, L"the Defender signature age", out) || !age.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Security};
    p.evidence = evidenceFrom({age.property, realtime.property});
    if (age.value >= threshold::kDefenderSignatureAgeDaysPossible) {
        p.status = Status::Possible;
        p.title = L"Microsoft Defender's signatures are " + num(age.value) + L" days old";
        p.explanation = L"Defender normally updates several times a day.";
        p.recommendation = L"Open Windows Security > Virus & threat protection > Protection updates.";
    } else {
        p.status = Status::Ok;
        p.title = L"Microsoft Defender's signatures are current (" + num(age.value) + L" day(s) old)";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void uac(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"security.uac");
    const auto on = f.flag(fact::kSecUacEnabled);
    if (noteUnavailable(on, r, c, L"the User Account Control settings", out) || !on.present()) return;
    const auto prompts = f.flag(fact::kSecUacPrompts);
    FindingParts p;
    p.tags = TagSet{Tag::Security};
    p.evidence = evidenceFrom({on.property, prompts.property});
    if (!on.value || (prompts.present() && !prompts.value)) {
        p.status = Status::Possible;
        p.tags.add(Tag::Misconfiguration);
        p.title = on.value ? L"User Account Control never asks before admin changes" : L"User Account Control is off";
        p.explanation = L"Programs can make system-wide changes without asking, which makes it easier for malware to "
                        L"take over the computer.";
        p.recommendation = L"Set Control Panel > User Account Control back to the default level.";
    } else {
        p.status = Status::Ok;
        p.title = L"User Account Control asks before admin changes";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void smb1(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"security.smb1");
    const auto v = f.flag(fact::kSecSmb1Enabled);
    if (noteUnavailable(v, r, c, L"whether SMBv1 is enabled", out) || !v.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Security};
    p.evidence = evidenceFrom({v.property});
    if (v.value) {
        p.status = Status::Possible;
        p.tags.add(Tag::Misconfiguration);
        p.title = L"The old SMBv1 file sharing protocol is enabled";
        p.explanation = L"SMBv1 is deprecated and was used by worms such as WannaCry. Only very old NAS boxes and "
                        L"printers still need it.";
        p.recommendation = L"Unless an old device needs it, turn off \"SMB 1.0/CIFS File Sharing Support\" in Windows "
                           L"Features.";
    } else {
        p.status = Status::Ok;
        p.title = L"SMBv1 is disabled";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void memoryIntegrity(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"security.memory-integrity");
    const auto v = f.flag(fact::kSecMemoryIntegrity);
    if (noteUnavailable(v, r, c, L"the memory integrity state", out) || !v.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Security};
    p.evidence = evidenceFrom({v.property});
    if (v.value) {
        p.status = Status::Ok;
        p.title = L"Core isolation memory integrity is on";
    } else {
        p.status = Status::Info;
        p.title = L"Core isolation memory integrity is off";
        p.explanation = L"Memory integrity blocks vulnerable or malicious drivers. It is off on many PCs because of "
                        L"incompatible drivers or for gaming performance.";
        p.recommendation = L"If you want it, turn it on in Windows Security > Device security > Core isolation.";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void bitLocker(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"security.bitlocker");
    const auto v = f.text(fact::kSecBitLockerSystemDrive);
    if (noteUnavailable(v, r, c, L"BitLocker on the Windows drive", out) || !v.present()) return;
    FindingParts p;
    p.status = Status::Info;
    p.evidence = evidenceFrom({v.property});
    p.title = L"BitLocker on the Windows drive: " + v.value;
    p.explanation = L"Shown for information. Drive encryption protects data if the computer is lost or stolen; keep "
                    L"the recovery key somewhere safe if it is on.";
    out.push_back(makeFinding(r, c, std::move(p)));
}

}  // namespace

std::span<const RuleInfo> osSecurityRules() { return kRules; }

void evaluateOsSecurity(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        const Facts f(c);
        if (c.category == Category::OsIntegrity) {
            sfcResult(c, f, out);
            updateService(c, f, out);
            updateAge(c, f, out);
            activation(c, f, out);
        } else if (c.category == Category::Security) {
            antivirus(c, f, out);
            defenderSignatures(c, f, out);
            uac(c, f, out);
            smb1(c, f, out);
            memoryIntegrity(c, f, out);
            bitLocker(c, f, out);
        }
    }
}

}  // namespace pchc::rules
