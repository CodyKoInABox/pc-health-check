// Small decoders for Windows security and servicing values (Security Center product state,
// UAC registry values, licensing status, BitLocker states, Device Guard services, optional
// feature state, hotfix install dates). Pure.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pchc::os {

// True for a Windows Update history title that is a Microsoft Defender update: the daily
// definitions ("Security Intelligence Update for Microsoft Defender Antivirus - KB2267602") and
// its platform / engine updates ("Update for Microsoft Defender Antivirus antimalware platform -
// KB4052623"). Windows records them like any update, so counting them would make "Windows
// installed an update today" true on every PC with Defender, however late the Windows updates
// themselves are. Matches the KB numbers (the same in every language) or the English title.
bool isDefenderUpdate(std::wstring_view updateTitle);

// SecurityCenter2 AntiVirusProduct.productState. The layout is not documented by Microsoft;
// this is the decoding Windows Security's own UI agrees with and that is widely used:
// bits 12..15 = scanner state (1 = on), bits 4..7 = definitions (0 = up to date).
struct AvState {
    bool enabled = false;
    bool upToDate = false;
};
AvState decodeAvProductState(std::uint32_t productState);

// UAC from HKLM\...\Policies\System. Missing values mean the Windows default.
struct UacLevel {
    bool enabled = true;      // EnableLUA != 0
    bool prompts = true;      // Admins are asked (ConsentPromptBehaviorAdmin != 0)
    std::wstring description;  // Matches the four positions of the UAC slider when it can.
};
UacLevel decodeUac(std::optional<std::int64_t> enableLua, std::optional<std::int64_t> consentPromptAdmin,
                   std::optional<std::int64_t> promptOnSecureDesktop);

// SoftwareLicensingProduct.LicenseStatus.
std::wstring licenseStatusName(std::int64_t status);

// Shell property System.Volume.BitLockerProtection (undocumented, read by Explorer):
// 1 on, 2 off, 3 encrypting, 4 decrypting, 5 suspended, 6 locked, 7 off (cannot be turned on),
// 8 waiting for activation.
std::wstring bitLockerShellStatusName(std::int64_t v);
// Win32_EncryptableVolume.ProtectionStatus: 0 off, 1 on, 2 unknown (locked).
std::wstring bitLockerProtectionStatusName(std::int64_t v);

// Win32_DeviceGuard.SecurityServicesRunning / Configured, as WMI arrays arrive ("1; 2").
// 2 = hypervisor-enforced code integrity (memory integrity).
bool deviceGuardHasService(std::wstring_view list, int service);
// Win32_DeviceGuard.VirtualizationBasedSecurityStatus: 0 off, 1 enabled not running, 2 running.
std::wstring vbsStatusName(std::int64_t v);

// Win32_OptionalFeature.InstallState: 1 enabled, 2 disabled, 3 absent, 4 unknown.
std::wstring optionalFeatureStateName(std::int64_t v);

// Win32_QuickFixEngineering.InstalledOn: "11/14/2026" (M/D/YYYY), sometimes "20261114" or a
// 16-digit hex FILETIME. Returns days since 1970-01-01 or nullopt.
std::optional<std::int64_t> parseHotfixDate(std::wstring_view text);

}  // namespace pchc::os
