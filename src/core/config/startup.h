// Programs that start with Windows: Run / RunOnce registry values, the Startup folders and
// Task Scheduler tasks with a logon trigger. Decoding and counting only; pure.
//
// Counts are information. Many startup programs make sign-in slower, but which ones matter is
// the user's call, so nothing here judges an individual entry.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/result.h"

namespace pchc::config {

enum class StartupKind : std::uint8_t { RunKey, RunOnceKey, StartupFolder, LogonTask };

struct StartupEntry {
    std::wstring name;     // Registry value name, file name or task path.
    std::wstring command;  // Command line, shortcut file path or task action.
    StartupKind kind = StartupKind::RunKey;
    bool enabled = true;   // StartupApproved (Task Manager's switch) or the task's Enabled flag.
};

// One place startup programs are registered: "HKCU Run", "Startup folder (all users)"...
struct StartupSource {
    std::wstring label;
    StartupKind kind = StartupKind::RunKey;
    Result<std::vector<StartupEntry>> entries;
};

// Task Manager's on/off switch, stored as a binary value under
// ...\Explorer\StartupApproved\{Run, Run32, StartupFolder}. The first byte's low bit is set
// when the user disabled the entry (02 / 06 = enabled, 03 / 07 = disabled). nullopt = no data.
std::optional<bool> approvedEnabled(std::span<const std::uint8_t> data);

struct StartupCounts {
    unsigned enabled = 0, disabled = 0;
    unsigned runKeys = 0, folders = 0, tasks = 0;  // Enabled entries by kind (RunOnce counts as a Run key).
    std::vector<std::wstring> unreadable;           // "Task Scheduler: Access is denied."
    bool complete() const { return unreadable.empty(); }
};

StartupCounts countStartup(const std::vector<StartupSource>& sources);

// "OneDrive: "C:\...\OneDrive.exe" /background" (+ " (disabled)").
std::wstring describeEntry(const StartupEntry& e);

// Task Scheduler folder paths of Windows' own tasks ("\Microsoft\..."), which are not
// programs the user installed and are left out of the logon-task list.
bool isWindowsTaskPath(std::wstring_view path);

}  // namespace pchc::config
