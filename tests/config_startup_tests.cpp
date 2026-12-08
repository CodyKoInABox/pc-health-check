#include <cstdint>
#include <vector>

#include "core/config/startup.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::config;

TEST_CASE("startup: StartupApproved first byte, low bit set = disabled") {
    const std::vector<std::uint8_t> on{0x02, 0, 0, 0}, onAlt{0x06}, off{0x03, 0, 0}, offAlt{0x07};
    CHECK(approvedEnabled(on) == true);
    CHECK(approvedEnabled(onAlt) == true);
    CHECK(approvedEnabled(off) == false);
    CHECK(approvedEnabled(offAlt) == false);
    CHECK(!(approvedEnabled(std::vector<std::uint8_t>{}).has_value()));
}

TEST_CASE("startup: counts enabled entries by kind and lists unreadable sources") {
    std::vector<StartupSource> s;
    s.push_back({L"HKCU Run", StartupKind::RunKey,
                 std::vector<StartupEntry>{{L"OneDrive", L"OneDrive.exe /background", StartupKind::RunKey, true},
                                           {L"Spotify", L"Spotify.exe", StartupKind::RunKey, false}}});
    s.push_back({L"HKCU RunOnce", StartupKind::RunOnceKey,
                 std::vector<StartupEntry>{{L"Setup", L"setup.exe", StartupKind::RunOnceKey, true}}});
    s.push_back({L"Startup folder", StartupKind::StartupFolder,
                 std::vector<StartupEntry>{{L"Tool.lnk", L"C:\\Startup\\Tool.lnk", StartupKind::StartupFolder, true}}});
    s.push_back({L"Task Scheduler", StartupKind::LogonTask, Result<std::vector<StartupEntry>>::fail(L"Access is denied.")});
    const StartupCounts c = countStartup(s);
    CHECK(c.enabled == 3);
    CHECK(c.disabled == 1);
    CHECK(c.runKeys == 2);
    CHECK(c.folders == 1);
    CHECK(c.tasks == 0);
    CHECK(!(c.complete()));
    CHECK(c.unreadable.size() == 1);
    if (!(c.unreadable.size() == 1)) return;
    CHECK(c.unreadable[0] == L"Task Scheduler: Access is denied.");
}

TEST_CASE("startup: entry text and Windows' own task paths") {
    CHECK(describeEntry({L"OneDrive", L"OneDrive.exe", StartupKind::RunKey, true}) == L"OneDrive: OneDrive.exe");
    CHECK(describeEntry({L"Tool", L"", StartupKind::RunKey, false}) == L"Tool (disabled)");
    CHECK(isWindowsTaskPath(L"\\Microsoft\\Windows\\UpdateOrchestrator\\Reboot"));
    CHECK(isWindowsTaskPath(L"\\microsoft\\Office\\Telemetry"));
    CHECK(!(isWindowsTaskPath(L"\\GoogleUpdateTaskMachineUA")));
    CHECK(!(isWindowsTaskPath(L"\\Micro")));
}
