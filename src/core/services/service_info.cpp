#include "core/services/service_info.h"

#include <algorithm>
#include <array>

#include "core/text.h"

namespace pchc::services {
namespace {

constexpr std::array<std::wstring_view, 6> kExitsByDesign = {
    // Updaters that run, check, and stop until the next scheduled run.
    L"gupdate",    // Google Update Service
    L"edgeupdate", // Microsoft Edge Update Service
    // .NET Framework native image generator: compiles, then stops itself.
    L"clr_optimization_v4.0.30319_32",
    L"clr_optimization_v4.0.30319_64",
    // Windows services that are delayed-automatic and idle out by design.
    L"sppsvc",      // Software Protection
    L"MapsBroker",  // Downloaded Maps Manager
};

constexpr CoreService kCore[] = {
    {L"EventLog", L"Windows Event Log", L"Windows cannot record or read event logs"},
    {L"CryptSvc", L"Cryptographic Services", L"file signatures, certificate roots and installs are not verified"},
    {L"W32Time", L"Windows Time", L"the clock is not kept in sync"},
    {L"wscsvc", L"Security Center", L"Windows cannot report the state of the firewall and antivirus"},
    {L"Winmgmt", L"Windows Management Instrumentation", L"WMI, which many tools and Windows itself use, does not work"},
    {L"Dhcp", L"DHCP Client", L"the computer cannot get an IP address automatically"},
    {L"Dnscache", L"DNS Client", L"name lookups lose their cache and some programs fail to resolve names"},
    {L"Schedule", L"Task Scheduler", L"scheduled tasks, including many Windows maintenance tasks, do not run"},
    {L"ProfSvc", L"User Profile Service", L"sign-in and loading user profiles can fail"},
    {L"gpsvc", L"Group Policy Client", L"Group Policy settings are not applied"},
    {L"UsoSvc", L"Update Orchestrator Service", L"Windows updates are not downloaded or installed"},
    {L"TrustedInstaller", L"Windows Modules Installer", L"Windows updates and optional features cannot be installed or removed"},
    {L"WaaSMedicSvc", L"Windows Update Medic Service", L"Windows cannot repair its own update components"},
};

std::wstring lower(std::wstring_view s) {
    std::wstring out(s);
    for (wchar_t& c : out)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return out;
}

std::wstring normalizeSlashes(std::wstring_view s) {
    std::wstring out(s);
    std::replace(out.begin(), out.end(), L'/', L'\\');
    return out;
}

// "\SystemRoot\x" -> "%SystemRoot%\x"; "\??\C:\x" -> "C:\x".
std::wstring normalizePrefix(std::wstring s) {
    if (s.starts_with(L"\\??\\")) s.erase(0, 4);
    if (s.size() >= 12 && equalsNoCase(std::wstring_view(s).substr(0, 12), L"\\SystemRoot\\")) s = L"%SystemRoot%\\" + s.substr(12);
    return s;
}

std::wstring withExe(std::wstring s) {
    const std::size_t slash = s.find_last_of(L'\\');
    const std::size_t dot = s.find_last_of(L'.');
    if (dot == std::wstring::npos || (slash != std::wstring::npos && dot < slash)) s += L".exe";
    return s;
}

}  // namespace

StartType startTypeFromDword(std::uint32_t v) {
    switch (v) {
        case 0: return StartType::Boot;
        case 1: return StartType::System;
        case 2: return StartType::Automatic;
        case 3: return StartType::Manual;
        case 4: return StartType::Disabled;
    }
    return StartType::Unknown;
}

RunState runStateFromDword(std::uint32_t v) {
    switch (v) {
        case 1: return RunState::Stopped;
        case 2: return RunState::StartPending;
        case 3: return RunState::StopPending;
        case 4: return RunState::Running;
        case 5: return RunState::ContinuePending;
        case 6: return RunState::PausePending;
        case 7: return RunState::Paused;
    }
    return RunState::Unknown;
}

std::wstring_view runStateName(RunState s) {
    switch (s) {
        case RunState::Stopped: return L"Stopped";
        case RunState::StartPending: return L"Starting";
        case RunState::StopPending: return L"Stopping";
        case RunState::Running: return L"Running";
        case RunState::ContinuePending: return L"Resuming";
        case RunState::PausePending: return L"Pausing";
        case RunState::Paused: return L"Paused";
        case RunState::Unknown: break;
    }
    return L"Unknown";
}

std::wstring_view startTypeName(StartType s) {
    switch (s) {
        case StartType::Boot: return L"Boot";
        case StartType::System: return L"System";
        case StartType::Automatic: return L"Automatic";
        case StartType::Manual: return L"Manual";
        case StartType::Disabled: return L"Disabled";
        case StartType::Unknown: break;
    }
    return L"Unknown";
}

std::wstring startTypeLabel(const ServiceConfig& c) {
    std::wstring s(startTypeName(c.start));
    if (c.start == StartType::Automatic && c.delayedAutoStart) s += L" (delayed start)";
    if (c.triggerStart.value_or(false) && c.start != StartType::Disabled) s += c.start == StartType::Automatic ? L", trigger start" : L" (trigger start)";
    return s;
}

std::span<const std::wstring_view> exitsByDesign() { return kExitsByDesign; }

AutoStartCheck checkAutomatic(const ServiceSnapshot& s) {
    if (s.perUserInstance) return {AutoStartVerdict::NotApplicable, L"per-user service instance"};
    if (!s.config) return {AutoStartVerdict::Unknown, s.config.error()};
    if (s.config->start != StartType::Automatic) return {AutoStartVerdict::NotApplicable, L"not an automatic service"};
    if (s.state != RunState::Stopped) return {AutoStartVerdict::Fine, L""};
    if (!s.config->triggerStart) return {AutoStartVerdict::Unknown, L"the service's triggers could not be read"};
    if (*s.config->triggerStart) return {AutoStartVerdict::Excused, L"trigger-start service: it starts and stops on demand"};
    for (std::wstring_view name : kExitsByDesign)
        if (equalsNoCase(name, s.name)) return {AutoStartVerdict::Excused, L"known to stop itself when its work is done"};
    if (s.win32ExitCode == 0) return {AutoStartVerdict::Excused, L"stopped cleanly (exit code 0)"};
    if (s.win32ExitCode == kExitNeverStarted) return {AutoStartVerdict::Excused, L"Windows has not tried to start it since boot"};
    return {AutoStartVerdict::Failed, L""};
}

std::span<const CoreService> coreServices() { return kCore; }

const CoreService* findCoreService(std::wstring_view keyName) {
    for (const CoreService& c : kCore)
        if (equalsNoCase(c.name, keyName)) return &c;
    return nullptr;
}

std::vector<std::wstring> imageCandidates(std::wstring_view imagePath) {
    std::wstring text = normalizePrefix(normalizeSlashes(trim(imagePath)));
    std::vector<std::wstring> out;
    if (text.empty()) return out;
    if (text.front() == L'"') {
        const std::size_t close = text.find(L'"', 1);
        std::wstring inner = text.substr(1, close == std::wstring::npos ? std::wstring::npos : close - 1);
        if (!inner.empty()) out.push_back(withExe(normalizePrefix(std::move(inner))));
        return out;
    }
    for (std::size_t at = text.find(L' '); at != std::wstring::npos; at = text.find(L' ', at + 1))
        if (at > 0) out.push_back(withExe(text.substr(0, at)));
    out.push_back(withExe(text));
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

bool isUnderDirectory(std::wstring_view path, std::wstring_view dir) {
    std::wstring d = lower(normalizeSlashes(dir));
    while (!d.empty() && d.back() == L'\\') d.pop_back();
    if (d.empty()) return false;
    const std::wstring p = lower(normalizeSlashes(path));
    return p.size() > d.size() && p.compare(0, d.size(), d) == 0 && p[d.size()] == L'\\';
}

BinaryState classifyProbes(std::span<const FileProbe> probes) {
    if (probes.empty()) return BinaryState::Unknown;
    bool allMissing = true;
    for (const FileProbe p : probes) {
        if (p == FileProbe::Found) return BinaryState::Present;
        if (p != FileProbe::NotFound) allMissing = false;
    }
    return allMissing ? BinaryState::Missing : BinaryState::Unknown;
}

BinaryCheck inspectBinary(std::wstring_view imagePath, std::wstring_view windowsDir,
                          const std::function<std::wstring(const std::wstring&)>& expand,
                          const std::function<FileProbe(const std::wstring&)>& probe) {
    BinaryCheck out;
    const std::vector<std::wstring> candidates = imageCandidates(imagePath);
    if (candidates.empty()) return out;
    // Shown when nothing is found: the last candidate that names an .exe ("C:\\Program Files\\X\\x.exe", not
    // the probe "C:\\Program.exe"), else the last one.
    std::wstring shown = candidates.back();
    for (const std::wstring& c : candidates)
        if (c.size() > 4 && equalsNoCase(std::wstring_view(c).substr(c.size() - 4), L".exe")) shown = c;
    shown = expand(shown);
    std::vector<FileProbe> results;
    std::wstring found;
    for (const std::wstring& raw : candidates) {
        const std::wstring path = expand(raw);
        const FileProbe r = probe(path);
        results.push_back(r);
        if (r == FileProbe::Found) {
            found = path;
            break;
        }
    }
    out.state = classifyProbes(results);
    out.path = found.empty() ? shown : found;
    out.thirdParty = !isUnderDirectory(out.path, windowsDir);
    return out;
}

}  // namespace pchc::services
