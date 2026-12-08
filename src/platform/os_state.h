// Read-only Windows servicing and configuration state: pending-restart markers, the Windows
// Update service start type, UAC policy values, the tail of CBS.log and temp folder sizes.
#pragma once

#include <cstddef>
#include <string>

#include "core/os/os_security_report.h"
#include "core/result.h"

namespace pchc::platform {

os::PendingRestart readPendingRestart();
Result<std::int64_t> readServiceStartType(const wchar_t* serviceName);
Result<os::UacValues> readUacValues();

// The last `maxBytes` of %windir%\Logs\CBS\CBS.log, opened read-only with full sharing.
Result<std::wstring> readCbsLogTail(std::size_t maxBytes);

// Total size of the files under `path` (no reparse points followed). Stops after `maxFiles`
// files or `maxMs` milliseconds and marks the result capped.
os::TempFolder measureFolder(std::wstring label, std::wstring path, std::size_t maxFiles, unsigned maxMs);
std::wstring userTempFolder();
std::wstring windowsTempFolder();
std::wstring windowsDirectory();

}  // namespace pchc::platform
