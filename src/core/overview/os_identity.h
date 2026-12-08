// Normalizes the raw Windows version data (registry CurrentVersion key) into what a report
// shows. Pure: the platform layer reads the registry, this decides what it means.
#pragma once

#include <cstdint>
#include <string>

#include "core/result.h"

namespace pchc::overview {

// Values of HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion, each read independently.
struct OsRegistry {
    Result<std::wstring> productName;     // ProductName, e.g. "Windows 10 Pro" (see windowsName)
    Result<std::wstring> editionId;       // EditionID, e.g. "Professional"
    Result<std::wstring> displayVersion;  // DisplayVersion, e.g. "23H2" (Windows 10 20H2 and later)
    Result<std::wstring> releaseId;       // ReleaseId, e.g. "1909" (older Windows 10)
    Result<std::wstring> buildNumber;     // CurrentBuildNumber, e.g. "22631"
    Result<std::int64_t> ubr;             // UBR: the revision after the build, e.g. 4317
    Result<std::int64_t> installDateUnixS;  // InstallDate (seconds since 1970)
};

struct OsIdentity {
    Result<std::wstring> name;     // "Windows 11 Pro"
    Result<std::wstring> edition;  // EditionID as reported
    Result<std::wstring> version;  // "23H2"
    Result<std::wstring> build;    // "22631.4317"
    Result<std::int64_t> buildNumber;  // 22631
    Result<std::int64_t> installUnixMs;
};

// First Windows 11 build. Windows 11 still reports "Windows 10" in ProductName on many
// installs, so the build number decides the marketing name, not the registry string.
constexpr std::int64_t kFirstWindows11Build = 22000;

// "Windows 11 Pro" from build + registry ProductName. Replaces a stale "Windows 10" prefix
// when the build is 22000 or later. Without ProductName, the family alone ("Windows 11") is
// returned when the build proves it; below build 10240 nothing is claimed.
Result<std::wstring> windowsName(const Result<std::int64_t>& buildNumber, const Result<std::wstring>& productName);

OsIdentity identifyOs(const OsRegistry& raw);

}  // namespace pchc::overview
