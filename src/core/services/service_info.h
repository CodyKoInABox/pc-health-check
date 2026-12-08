// What the Service Control Manager says about one Windows service, and the pure decisions made
// from it: is an automatic service that is stopped a failure, is the executable missing, is a
// disabled service one that Windows needs. No Windows headers; the platform layer fills the
// snapshots and the rules judge the facts built from them.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace pchc::services {

// SERVICE_AUTO_START / DEMAND_START / DISABLED (the driver-only boot and system starts are
// kept so a value is never silently mapped to something else).
enum class StartType : std::uint8_t { Boot, System, Automatic, Manual, Disabled, Unknown };
enum class RunState : std::uint8_t { Stopped, StartPending, StopPending, Running, ContinuePending, PausePending, Paused, Unknown };

StartType startTypeFromDword(std::uint32_t v);  // 0 boot, 1 system, 2 auto, 3 demand, 4 disabled
RunState runStateFromDword(std::uint32_t v);    // SERVICE_STOPPED (1) ... SERVICE_PAUSED (7)
std::wstring_view runStateName(RunState s);

// Does the file an ImagePath points to exist? Unknown when Windows could not say (access denied,
// a network path...), which is never reported as missing.
enum class BinaryState : std::uint8_t { Present, Missing, Unknown };

struct BinaryCheck {
    BinaryState state = BinaryState::Unknown;
    std::wstring path;      // The executable that was found, or the first place that was tried.
    bool thirdParty = false;  // Not under the Windows folder.
};

struct ServiceConfig {
    StartType start = StartType::Unknown;
    bool delayedAutoStart = false;
    std::optional<bool> triggerStart;  // nullopt: the trigger list could not be read.
    std::wstring imagePath;            // ImagePath as stored (arguments included).
    std::optional<BinaryCheck> binary;
};

struct ServiceSnapshot {
    std::wstring name;         // Service key name, e.g. "wuauserv".
    std::wstring displayName;  // "Windows Update".
    RunState state = RunState::Unknown;
    std::uint32_t win32ExitCode = 0;
    std::uint32_t specificExitCode = 0;
    std::wstring exitText;         // Windows' text for win32ExitCode; empty for 0.
    bool perUserInstance = false;  // "CDPUserSvc_1a2b3": created per sign-in, not judged.
    Result<ServiceConfig> config;  // Failure: the SCM refused or could not read the configuration.
};

std::wstring_view startTypeName(StartType s);
// "Automatic", "Automatic (delayed start)", "Automatic (trigger start)", "Manual"...
std::wstring startTypeLabel(const ServiceConfig& c);

// --- Stopped automatic services ----------------------------------------------------------

enum class AutoStartVerdict : std::uint8_t {
    NotApplicable,  // Not an automatic service, or a per-user instance.
    Fine,           // Running (or starting).
    Excused,        // Stopped, but not a failure: see `why`.
    Failed,         // Stopped with a non-zero exit code and nothing excuses it.
    Unknown,        // The configuration or trigger list could not be read: not judged.
};

struct AutoStartCheck {
    AutoStartVerdict verdict = AutoStartVerdict::NotApplicable;
    std::wstring why;  // For Excused and Unknown: the reason, for the docs and tests.
};

// ERROR_SERVICE_NEVER_STARTED: Windows has not tried to start the service since boot.
inline constexpr std::uint32_t kExitNeverStarted = 1077;

// Services that are automatic (usually delayed) and stop themselves when their work is done, so
// a stopped state is by design. Matched on the key name, case-insensitively.
std::span<const std::wstring_view> exitsByDesign();

// Never judges a stopped automatic service by its state alone: trigger-start services, exit code 0,
// "never started" and the list above are all excused.
AutoStartCheck checkAutomatic(const ServiceSnapshot& s);

// --- Core services -------------------------------------------------------------------------

struct CoreService {
    std::wstring_view name;         // Key name.
    std::wstring_view displayName;
    std::wstring_view role;         // What stops working, one clause.
};
std::span<const CoreService> coreServices();
const CoreService* findCoreService(std::wstring_view keyName);

// --- Executable path ---------------------------------------------------------------------

// The files Windows would try to start for an ImagePath, in order, before environment variables
// are expanded. Quoted: the quoted part. Unquoted: every prefix that ends at a space (as
// CreateProcess probes "C:\Program.exe", "C:\Program Files\X\x.exe", ...), then the whole text.
// A name without an extension gets ".exe". "\SystemRoot\" and "\??\" prefixes are normalized.
std::vector<std::wstring> imageCandidates(std::wstring_view imagePath);

// Case-insensitive "path is inside dir" with either slash direction; false when dir is empty.
bool isUnderDirectory(std::wstring_view path, std::wstring_view dir);

enum class FileProbe : std::uint8_t { Found, NotFound, Error };
BinaryState classifyProbes(std::span<const FileProbe> probes);

// Walks the candidates: `expand` resolves %VARS%, `probe` looks the file up. The path is the
// first candidate found, else the one that names the executable. `windowsDir` decides `thirdParty` (the path
// of the executable that was found, or the first candidate, is outside it).
BinaryCheck inspectBinary(std::wstring_view imagePath, std::wstring_view windowsDir,
                          const std::function<std::wstring(const std::wstring&)>& expand,
                          const std::function<FileProbe(const std::wstring&)>& probe);

}  // namespace pchc::services
