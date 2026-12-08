// Turns what the OS integrity and security collector read (registry markers, CBS.log,
// Windows Update history, Security Center, Defender, firewall, UAC, Device Guard, SMBv1,
// BitLocker, licensing, restore points, temp folders) into report components with the rule
// facts of core/rules/facts.h. Pure.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/model.h"
#include "core/os/cbs_log.h"
#include "core/result.h"

namespace pchc::os {

struct PendingRestart {
    Result<bool> servicing;       // HKLM\...\Component Based Servicing\RebootPending exists
    Result<bool> windowsUpdate;   // HKLM\...\WindowsUpdate\Auto Update\RebootRequired exists
    Result<bool> fileRenames;     // Session Manager PendingFileRenameOperations is not empty
    Result<bool> computerRename;  // ActiveComputerName differs from ComputerName
};

struct UpdateHistoryEntry {
    std::int64_t dateMs = 0;  // UTC
    std::wstring title;
    int operation = 1;   // 1 install, 2 uninstall (UpdateOperation)
    int resultCode = 0;  // OperationResultCode: 2 succeeded, 3 succeeded with errors, 4 failed, 5 aborted
};

struct UpdateReading {
    Result<std::vector<UpdateHistoryEntry>> history;  // Windows Update Agent QueryHistory
    Result<std::vector<std::int64_t>> hotfixDays;     // Win32_QuickFixEngineering InstalledOn (fallback)
    Result<std::int64_t> serviceStart;                // wuauserv Start: 2 auto, 3 manual, 4 disabled
};

struct AvProduct {
    std::wstring name;
    std::uint32_t productState = 0;
};

// MSFT_MpComputerStatus; nullopt = the provider did not report the field.
struct DefenderStatus {
    std::optional<bool> realtime, antivirusEnabled, tamperProtected;
    std::optional<std::int64_t> signatureAgeDays, quickScanAgeDays, fullScanAgeDays;
    std::wstring signatureVersion, runningMode;
};

struct FirewallProfiles {
    Result<bool> domain, privateNetwork, publicNetwork;
};

struct UacValues {
    std::optional<std::int64_t> enableLua, consentPromptAdmin, promptOnSecureDesktop;
};

struct DeviceGuardState {
    std::optional<std::int64_t> vbsStatus;
    std::wstring servicesRunning, servicesConfigured;  // "1; 2"
};

struct BitLockerVolume {
    std::wstring drive;  // "C:"
    bool systemDrive = false;
    Result<std::wstring> status;
};

struct Activation {
    std::wstring name;
    std::int64_t licenseStatus = 0;
};

struct RestorePoints {
    std::int64_t count = 0;
    std::optional<std::int64_t> latestMs;
    std::wstring latestDescription;
};

struct TempFolder {
    std::wstring label, path;
    Result<std::uint64_t> bytes;
    std::uint64_t files = 0;
    bool capped = false;  // Stopped early: the size is a lower bound.
};

struct OsSecurityInputs {
    std::int64_t nowMs = 0;
    PendingRestart restart;
    Result<CbsLogSummary> cbs;
    UpdateReading update;
    Result<std::vector<AvProduct>> antivirus;
    Result<DefenderStatus> defender;
    FirewallProfiles firewall;
    Result<UacValues> uac;
    Result<DeviceGuardState> deviceGuard;
    Result<std::int64_t> smb1FeatureState;  // Win32_OptionalFeature SMB1Protocol InstallState
    std::wstring bitLockerSource;           // Which API produced the volume states.
    Result<std::vector<BitLockerVolume>> bitlocker;
    Result<Activation> activation;
    Result<RestorePoints> restorePoints;
    std::vector<TempFolder> temp;
};

std::vector<Component> buildOsSecurityComponents(const OsSecurityInputs& in);

// True for Security Center names of Microsoft's own antivirus ("Windows Defender").
bool isMicrosoftDefender(std::wstring_view productName);

}  // namespace pchc::os
