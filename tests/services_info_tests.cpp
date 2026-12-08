#include "core/services/service_info.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::services;

namespace {

ServiceSnapshot svc(const wchar_t* name, StartType start, RunState state, std::uint32_t exitCode, bool trigger = false,
                    bool delayed = false) {
    ServiceSnapshot s;
    s.name = name;
    s.displayName = name;
    s.state = state;
    s.win32ExitCode = exitCode;
    ServiceConfig c;
    c.start = start;
    c.delayedAutoStart = delayed;
    c.triggerStart = trigger;
    s.config = c;
    return s;
}

AutoStartVerdict verdict(const ServiceSnapshot& s) { return checkAutomatic(s).verdict; }

}  // namespace

TEST_CASE("services: SCM numbers map to start types and states") {
    CHECK(startTypeFromDword(2) == StartType::Automatic);
    CHECK(startTypeFromDword(4) == StartType::Disabled);
    CHECK(startTypeFromDword(9) == StartType::Unknown);
    CHECK(runStateFromDword(1) == RunState::Stopped);
    CHECK(runStateFromDword(4) == RunState::Running);
    CHECK(runStateFromDword(0) == RunState::Unknown);
}

TEST_CASE("services: start type labels say delayed and trigger start") {
    ServiceConfig c;
    c.start = StartType::Automatic;
    CHECK(startTypeLabel(c) == L"Automatic");
    c.delayedAutoStart = true;
    CHECK(startTypeLabel(c) == L"Automatic (delayed start)");
    c.triggerStart = true;
    CHECK(startTypeLabel(c) == L"Automatic (delayed start), trigger start");
    c.start = StartType::Manual;
    c.delayedAutoStart = false;
    CHECK(startTypeLabel(c) == L"Manual (trigger start)");
    c.start = StartType::Disabled;
    CHECK(startTypeLabel(c) == L"Disabled");
}

TEST_CASE("services: a stopped automatic service with an error is a failure") {
    CHECK(verdict(svc(L"Foo", StartType::Automatic, RunState::Stopped, 1067)) == AutoStartVerdict::Failed);
    CHECK(verdict(svc(L"Foo", StartType::Automatic, RunState::Stopped, 1066)) == AutoStartVerdict::Failed);
    CHECK(verdict(svc(L"Foo", StartType::Automatic, RunState::Stopped, 1053, false, true)) == AutoStartVerdict::Failed);
}

TEST_CASE("services: state alone never makes a stopped automatic service a failure") {
    CHECK(verdict(svc(L"Foo", StartType::Automatic, RunState::Stopped, 0)) == AutoStartVerdict::Excused);
    CHECK(verdict(svc(L"Foo", StartType::Automatic, RunState::Stopped, kExitNeverStarted)) == AutoStartVerdict::Excused);
    CHECK(verdict(svc(L"Foo", StartType::Automatic, RunState::Stopped, 1067, true)) == AutoStartVerdict::Excused);  // trigger start
    CHECK(verdict(svc(L"GUpdate", StartType::Automatic, RunState::Stopped, 1)) == AutoStartVerdict::Excused);       // allowlist, any case
    CHECK(verdict(svc(L"edgeupdate", StartType::Automatic, RunState::Stopped, 1, false, true)) == AutoStartVerdict::Excused);
}

TEST_CASE("services: only automatic, non-user services are judged") {
    CHECK(verdict(svc(L"Foo", StartType::Manual, RunState::Stopped, 1067)) == AutoStartVerdict::NotApplicable);
    CHECK(verdict(svc(L"Foo", StartType::Disabled, RunState::Stopped, 1067)) == AutoStartVerdict::NotApplicable);
    CHECK(verdict(svc(L"Foo", StartType::Automatic, RunState::Running, 0)) == AutoStartVerdict::Fine);
    CHECK(verdict(svc(L"Foo", StartType::Automatic, RunState::StartPending, 0)) == AutoStartVerdict::Fine);
    ServiceSnapshot user = svc(L"CDPUserSvc_1a2b3", StartType::Automatic, RunState::Stopped, 1067);
    user.perUserInstance = true;
    CHECK(verdict(user) == AutoStartVerdict::NotApplicable);
}

TEST_CASE("services: unreadable configuration or triggers are not judged") {
    ServiceSnapshot s;
    s.name = L"Foo";
    s.state = RunState::Stopped;
    s.win32ExitCode = 1067;
    s.config = Result<ServiceConfig>::fail(L"Access is denied.");
    const AutoStartCheck denied = checkAutomatic(s);
    CHECK(denied.verdict == AutoStartVerdict::Unknown);
    CHECK(denied.why == L"Access is denied.");
    ServiceSnapshot noTriggers = svc(L"Foo", StartType::Automatic, RunState::Stopped, 1067);
    noTriggers.config->triggerStart.reset();
    CHECK(verdict(noTriggers) == AutoStartVerdict::Unknown);
}

TEST_CASE("services: the core list holds what Microsoft says not to disable, and not the update service") {
    CHECK(findCoreService(L"eventlog"));
    CHECK(findCoreService(L"CryptSvc"));
    CHECK(findCoreService(L"W32Time"));
    CHECK(findCoreService(L"wscsvc"));
    CHECK(findCoreService(L"UsoSvc"));
    CHECK(!findCoreService(L"wuauserv"));  // the OS rules own it
    CHECK(!findCoreService(L"BITS"));      // "OK to disable" in Microsoft's guidance
    CHECK(!findCoreService(L"Spooler"));
    for (const CoreService& c : coreServices()) CHECK(!c.role.empty() && !c.displayName.empty());
}

TEST_CASE("services: image paths become the files Windows would try") {
    CHECK(imageCandidates(L"\"C:\\Program Files\\Acme\\acme svc.exe\" --run") == std::vector<std::wstring>{L"C:\\Program Files\\Acme\\acme svc.exe"});
    CHECK(imageCandidates(L"C:\\Tools\\svc.exe -k group") ==
          (std::vector<std::wstring>{L"C:\\Tools\\svc.exe", L"C:\\Tools\\svc.exe -k", L"C:\\Tools\\svc.exe -k group"}));
    const auto spaced = imageCandidates(L"C:\\Program Files\\Acme\\acme.exe");
    CHECK(spaced.size() == 2);
    if (spaced.size() == 2) {
        CHECK(spaced[0] == L"C:\\Program.exe");
        CHECK(spaced[1] == L"C:\\Program Files\\Acme\\acme.exe");
    }
    CHECK(imageCandidates(L"\\SystemRoot\\System32\\svchost.exe -k netsvcs").front() == L"%SystemRoot%\\System32\\svchost.exe");
    CHECK(imageCandidates(L"\\??\\C:\\Windows\\foo.exe").front() == L"C:\\Windows\\foo.exe");
    CHECK(imageCandidates(L"C:/Tools/svc").front() == L"C:\\Tools\\svc.exe");
    CHECK(imageCandidates(L"   ").empty());
    CHECK(imageCandidates(L"\"\"").empty());
}

TEST_CASE("services: directory test ignores case and slash direction") {
    CHECK(isUnderDirectory(L"C:\\Windows\\System32\\svchost.exe", L"c:\\windows"));
    CHECK(isUnderDirectory(L"c:/windows/system32/x.exe", L"C:\\Windows\\"));
    CHECK(!isUnderDirectory(L"C:\\Windows.old\\x.exe", L"C:\\Windows"));
    CHECK(!isUnderDirectory(L"C:\\Windows", L"C:\\Windows"));
    CHECK(!isUnderDirectory(L"C:\\Program Files\\x.exe", L""));
}

TEST_CASE("services: a binary is missing only when every probe says not found") {
    CHECK(classifyProbes({}) == BinaryState::Unknown);
    const FileProbe none[] = {FileProbe::NotFound, FileProbe::NotFound};
    CHECK(classifyProbes(none) == BinaryState::Missing);
    const FileProbe denied[] = {FileProbe::NotFound, FileProbe::Error};
    CHECK(classifyProbes(denied) == BinaryState::Unknown);
    const FileProbe found[] = {FileProbe::NotFound, FileProbe::Found};
    CHECK(classifyProbes(found) == BinaryState::Present);
}

TEST_CASE("services: inspecting a binary expands variables, finds the executable and flags third parties") {
    const auto expand = [](const std::wstring& p) {
        std::wstring out = p;
        const std::wstring var = L"%SystemRoot%";
        if (out.starts_with(var)) out = L"C:\\Windows" + out.substr(var.size());
        return out;
    };
    const auto probe = [](const std::wstring& p) {
        return p == L"C:\\Program Files\\Acme\\acme.exe" || p == L"C:\\Windows\\System32\\svchost.exe" ? FileProbe::Found : FileProbe::NotFound;
    };
    const BinaryCheck ok = inspectBinary(L"C:\\Program Files\\Acme\\acme.exe /service", L"C:\\Windows", expand, probe);
    CHECK(ok.state == BinaryState::Present);
    CHECK(ok.path == L"C:\\Program Files\\Acme\\acme.exe");
    CHECK(ok.thirdParty);
    const BinaryCheck sys = inspectBinary(L"%SystemRoot%\\System32\\svchost.exe -k netsvcs", L"C:\\Windows", expand, probe);
    CHECK(sys.state == BinaryState::Present);
    CHECK(!sys.thirdParty);
    const BinaryCheck gone = inspectBinary(L"C:\\Program Files\\Gone\\gone.exe", L"C:\\Windows", expand, probe);
    CHECK(gone.state == BinaryState::Missing);
    CHECK(gone.path == L"C:\\Program Files\\Gone\\gone.exe");
    CHECK(gone.thirdParty);
    const BinaryCheck empty = inspectBinary(L"", L"C:\\Windows", expand, probe);
    CHECK(empty.state == BinaryState::Unknown);
}
