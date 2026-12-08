#include "core/os/labels.h"

namespace pchc::os {
namespace {

struct Label {
    std::wstring_view key, text;
};

constexpr Label kLabels[] = {
    {L"os.pending_reboot", L"Restart pending"},
    {L"os.restart.reasons", L"Waiting for"},
    {L"os.restart.servicing", L"Servicing (CBS) marker"},
    {L"os.restart.windows_update", L"Windows Update marker"},
    {L"os.restart.file_renames", L"Pending file replacements"},
    {L"os.restart.computer_rename", L"Computer rename pending"},
    {L"os.component_store_corrupt", L"Component store damaged"},
    {L"os.dism_last_scan", L"Last DISM scan"},
    {L"os.dism_detected", L"DISM: damage found"},
    {L"os.dism_repaired", L"DISM: damage repaired"},
    {L"os.sfc_last_run", L"Last sfc run"},
    {L"os.sfc_mode", L"sfc mode"},
    {L"os.sfc_completed", L"sfc finished"},
    {L"os.sfc_repaired_files", L"sfc: files repaired"},
    {L"os.sfc_unrepaired_files", L"sfc: files not repaired"},
    {L"os.sfc_note", L"System File Checker"},
    {L"os.update_service_start", L"Update service start"},
    {L"os.update_service_disabled", L"Update service disabled"},
    {L"os.update_history_entries", L"Update history entries"},
    {L"os.update_failures_30d", L"Failed installs (30 days)"},
    {L"os.last_update_date", L"Last successful install"},
    {L"os.last_update_title", L"Last update installed"},
    {L"os.days_since_last_update", L"Days since last install"},
    {L"os.license_name", L"License"},
    {L"os.activation_status", L"Activation status"},
    {L"os.activated", L"Activated"},
    {L"os.restore_points", L"Restore points"},
    {L"os.restore_latest", L"Latest restore point"},
    {L"os.restore_latest_description", L"Latest restore point name"},
    {L"security.antivirus_active", L"Antivirus active"},
    {L"security.antivirus_up_to_date", L"Antivirus up to date"},
    {L"security.third_party_antivirus_active", L"Third-party antivirus active"},
    {L"security.defender_mode", L"Defender mode"},
    {L"security.defender_status", L"Defender status"},
    {L"security.defender_realtime", L"Defender real-time protection"},
    {L"security.defender_antivirus_enabled", L"Defender antivirus enabled"},
    {L"security.defender_tamper_protection", L"Defender tamper protection"},
    {L"security.defender_signature_version", L"Defender signature version"},
    {L"security.defender_signature_age_days", L"Defender signature age"},
    {L"security.defender_quick_scan", L"Defender last quick scan"},
    {L"security.defender_full_scan", L"Defender last full scan"},
    {L"security.firewall_all_profiles", L"Firewall on for all profiles"},
    {L"security.firewall_domain", L"Firewall: domain network"},
    {L"security.firewall_private", L"Firewall: private network"},
    {L"security.firewall_public", L"Firewall: public network"},
    {L"security.uac_level", L"UAC level"},
    {L"security.uac_enabled", L"UAC enabled"},
    {L"security.uac_prompts", L"UAC asks administrators"},
    {L"security.vbs_status", L"Virtualization-based security"},
    {L"security.memory_integrity", L"Memory integrity running"},
    {L"security.memory_integrity_configured", L"Memory integrity configured"},
    {L"security.smb1_feature", L"SMB 1.0 feature"},
    {L"security.smb1_enabled", L"SMBv1 enabled"},
    {L"security.bitlocker_system_drive", L"Windows drive"},
};

struct Prefix {
    std::wstring_view prefix, text;
};

constexpr Prefix kPrefixes[] = {
    {L"security.antivirus.", L"Antivirus product"},
    {L"security.bitlocker.", L"Drive "},
    {L"os.temp.", L"Temp folder: "},
};

}  // namespace

std::wstring propertyLabel(std::wstring_view key) {
    for (const Label& l : kLabels)
        if (l.key == key) return std::wstring(l.text);
    for (const Prefix& p : kPrefixes) {
        if (!key.starts_with(p.prefix)) continue;
        const std::wstring_view rest = key.substr(p.prefix.size());
        if (p.prefix == L"security.antivirus.") return std::wstring(p.text) + L" " + std::to_wstring(rest.size() ? rest[0] - L'0' + 1 : 1);
        return std::wstring(p.text) + std::wstring(rest);
    }
    return std::wstring(key);
}

}  // namespace pchc::os
