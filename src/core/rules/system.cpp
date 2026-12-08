#include "core/rules/system.h"

#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

// The built-in "Power saver" plan; compared by GUID because plan names are localized.
// Source: Microsoft power scheme GUIDs (GUID_MAX_POWER_SAVINGS).
constexpr const wchar_t* kPowerSaverGuid = L"a1841308-3541-4fab-bc81-f71556f20b4a";

constexpr RuleInfo kRules[] = {
    {L"os.pending-reboot", Category::OsIntegrity, L"Pending restart", L"os.pending_reboot",
     L"Restart pending = possible (maintenance)", L"Windows servicing / Windows Update pending-restart markers"},
    {L"os.component-store", Category::OsIntegrity, L"Windows component store health", L"os.component_store_corrupt",
     L"Corrupt = confirmed problem", L"Last DISM scan summary in CBS.log (results of a scan that already ran)"},
    {L"security.defender", Category::Security, L"Microsoft Defender real-time protection",
     L"security.defender_realtime, security.third_party_antivirus_active",
     L"Off = possible; off while another antivirus is active = info", L"Windows Security status"},
    {L"security.firewall", Category::Security, L"Windows Firewall", L"security.firewall_all_profiles",
     L"Any profile off = possible", L"Windows Firewall profile settings"},
    {L"security.secure-boot", Category::Security, L"Secure Boot", L"security.secure_boot", L"Off = possible",
     L"UEFI Secure Boot state"},
    {L"config.power-plan", Category::Configuration, L"Power plan on mains power",
     L"power.plan_guid, power.on_ac", L"Power saver while on mains power = possible", L"Microsoft power scheme GUIDs"},
    {L"config.bios-age", Category::Configuration, L"Firmware age", L"bios.age_years",
     L">= 10 years = possible (maintenance); >= 5 years = information", L"Heuristic; SMBIOS BIOS release date"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

template <class T>
bool unavailable(const Fact<T>& fact, std::wstring_view id, const Component& c, const wchar_t* what,
                 std::vector<Finding>& out) {
    return noteUnavailable(fact, rule(id), c, what, out);
}

void pendingReboot(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto v = f.flag(fact::kOsPendingReboot);
    if (unavailable(v, L"os.pending-reboot", c, L"Pending restart", out) || !v.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Maintenance};
    p.evidence = evidenceFrom({v.property});
    if (v.value) {
        p.status = Status::Possible;
        p.title = L"Windows is waiting for a restart";
        p.explanation = L"An update or installation has finished its work only in part and needs a restart to complete. "
                        L"Until then, fixes may not be active and further updates can fail.";
        p.recommendation = L"Save your work and restart the computer.";
    } else {
        p.status = Status::Ok;
        p.title = L"No restart is pending";
        p.explanation = L"Windows reports no update or installation waiting for a restart.";
    }
    out.push_back(makeFinding(rule(L"os.pending-reboot"), c, std::move(p)));
}

void componentStore(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto v = f.flag(fact::kOsComponentStoreCorrupt);
    if (unavailable(v, L"os.component-store", c, L"Windows component store", out) || !v.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({v.property});
    if (v.value) {
        p.status = Status::Confirmed;
        p.title = L"Windows reports damage in its component store";
        p.explanation = L"The store that Windows uses to install updates and repair itself has corrupted files. This "
                        L"can make updates fail and can cause odd behaviour.";
        p.recommendation = L"From an administrator command prompt, run DISM /Online /Cleanup-Image /RestoreHealth, "
                           L"then sfc /scannow. This program never runs repairs by itself.";
    } else {
        p.status = Status::Ok;
        p.title = L"The Windows component store reports no damage";
        p.explanation = L"The last DISM scan Windows recorded found the component store healthy (or repaired it).";
    }
    out.push_back(makeFinding(rule(L"os.component-store"), c, std::move(p)));
}

// Common shape for a boolean security setting where false is the concern.
struct SecurityFlag {
    std::wstring_view id;
    const wchar_t* key;
    const wchar_t* what;
    const wchar_t* okTitle;
    const wchar_t* badTitle;
    const wchar_t* badExplanation;
    const wchar_t* advice;
};

void securityFlag(const SecurityFlag& s, const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto v = f.flag(s.key);
    if (unavailable(v, s.id, c, s.what, out) || !v.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Security};
    p.evidence = evidenceFrom({v.property});
    if (v.value) {
        p.status = Status::Ok;
        p.title = s.okTitle;
        p.explanation = L"This protection is switched on.";
    } else {
        p.status = Status::Possible;
        p.title = s.badTitle;
        p.explanation = s.badExplanation;
        p.recommendation = s.advice;
    }
    out.push_back(makeFinding(rule(s.id), c, std::move(p)));
}

// Windows turns Defender's real-time protection off by design when another antivirus is active.
bool defenderReplaced(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto realtime = f.flag(fact::kSecDefenderRealtime);
    const auto other = f.flag(fact::kSecThirdPartyAntivirusActive);
    if (!realtime.present() || realtime.value || !other.present() || !other.value) return false;
    FindingParts p;
    p.status = Status::Info;
    p.tags = TagSet{Tag::Security};
    p.evidence = evidenceFrom({realtime.property, other.property});
    p.title = L"Microsoft Defender is off because another antivirus is active";
    p.explanation = L"Windows switches Defender's real-time protection off when another antivirus product registers "
                    L"with Windows Security. That is expected.";
    out.push_back(makeFinding(rule(L"security.defender"), c, std::move(p)));
    return true;
}

void powerPlan(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto guid = f.text(fact::kPowerPlanGuid);
    const auto ac = f.flag(fact::kPowerOnAc);
    if (unavailable(guid, L"config.power-plan", c, L"Power plan", out)) return;
    if (unavailable(ac, L"config.power-plan", c, L"Power plan", out)) return;
    if (!guid.present() || !ac.present()) return;
    const auto name = f.text(fact::kPowerPlanName);
    FindingParts p;
    p.tags = TagSet{Tag::Bottleneck, Tag::Misconfiguration};
    p.evidence = evidenceFrom({guid.property, ac.property, name.property});
    if (ac.value && guid.value == kPowerSaverGuid) {
        p.status = Status::Possible;
        p.title = L"The Power saver plan is active while plugged in";
        p.explanation = L"Power saver limits processor speed to save energy, which makes the computer slower even when "
                        L"it is plugged in.";
        p.recommendation = L"Switch to the Balanced plan in Power Options unless you chose this on purpose.";
    } else {
        p.status = Status::Ok;
        p.title = name.present() ? L"Power plan: " + name.value : std::wstring(L"The power plan does not limit performance");
        p.explanation = L"The active power plan is not the Power saver plan while on mains power.";
    }
    out.push_back(makeFinding(rule(L"config.power-plan"), c, std::move(p)));
}

void biosAge(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto years = f.number(fact::kBiosAgeYears);
    if (unavailable(years, L"config.bios-age", c, L"Firmware age", out) || !years.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Maintenance};
    p.evidence = evidenceFrom({years.property});
    const std::wstring v = num(years.value);
    if (years.value >= threshold::kBiosAgeYearsPossible) {
        p.status = Status::Possible;
        p.title = L"The firmware (BIOS/UEFI) is " + v + L" years old";
        p.explanation = L"Firmware this old has probably missed processor microcode and security fixes that were "
                        L"published since. This program cannot tell whether a newer version exists for this board.";
        p.recommendation = L"Look at the computer or motherboard maker's support page for a firmware update, and "
                           L"follow its instructions carefully.";
    } else if (years.value >= threshold::kBiosAgeYearsInfo) {
        p.status = Status::Info;
        p.title = L"The firmware (BIOS/UEFI) is " + v + L" years old";
        p.explanation = L"Manufacturers publish firmware updates for stability, security and compatibility. Age alone "
                        L"does not mean a problem, and this program cannot tell whether an update exists.";
        p.recommendation = L"Look at the computer or motherboard maker's support page for firmware updates.";
    } else {
        p.status = Status::Ok;
        p.title = L"The firmware (BIOS/UEFI) is " + v + L" years old";
        p.explanation = L"The firmware date is recent.";
    }
    out.push_back(makeFinding(rule(L"config.bios-age"), c, std::move(p)));
}

}  // namespace

std::span<const RuleInfo> systemRules() { return kRules; }

void evaluateSystem(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        const Facts f(c);
        switch (c.category) {
            case Category::OsIntegrity:
                pendingReboot(c, f, out);
                componentStore(c, f, out);
                break;
            case Category::Security:
                if (!defenderReplaced(c, f, out)) {
                    securityFlag({L"security.defender", fact::kSecDefenderRealtime, L"Defender real-time protection",
                                  L"Microsoft Defender real-time protection is on", L"Microsoft Defender real-time protection is off",
                                  L"Real-time protection scans files as they are used. If another antivirus product is "
                                  L"installed and active, Windows turns Defender off on purpose, so this is only a concern "
                                  L"when nothing else protects the computer.",
                                  L"Open Windows Security and check that some antivirus protection is active."},
                                 c, f, out);
                }
                securityFlag({L"security.firewall", fact::kSecFirewallAllProfiles, L"Windows Firewall",
                              L"Windows Firewall is on for every network profile", L"Windows Firewall is off for at least one network profile",
                              L"The firewall blocks unwanted incoming connections. A third-party firewall may replace it.",
                              L"Open Windows Security > Firewall and turn it on unless another firewall is active."},
                             c, f, out);
                securityFlag({L"security.secure-boot", fact::kSecSecureBoot, L"Secure Boot",
                              L"Secure Boot is on", L"Secure Boot is off",
                              L"Secure Boot makes the firmware start only trusted boot software, which blocks a class of "
                              L"boot-time malware. It is also a Windows 11 requirement.",
                              L"If your computer supports it, turn Secure Boot on in the BIOS/UEFI settings."},
                             c, f, out);
                break;
            case Category::Configuration:
                powerPlan(c, f, out);
                biosAge(c, f, out);
                break;
            default: break;
        }
    }
}

}  // namespace pchc::rules
