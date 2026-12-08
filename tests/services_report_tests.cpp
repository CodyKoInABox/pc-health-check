#include <algorithm>

#include "core/rules/facts.h"
#include "core/services/services_report.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::services;
namespace fact = pchc::rules::fact;

namespace {

ServiceSnapshot svc(const wchar_t* name, const wchar_t* display, StartType start, RunState state, std::uint32_t exitCode = 0) {
    ServiceSnapshot s;
    s.name = name;
    s.displayName = display;
    s.state = state;
    s.win32ExitCode = exitCode;
    if (exitCode) s.exitText = L"The process terminated unexpectedly.";
    ServiceConfig c;
    c.start = start;
    c.triggerStart = false;
    s.config = c;
    return s;
}

const Component* find(const std::vector<Component>& cs, const std::wstring& id) {
    for (const Component& c : cs)
        if (c.id == id) return &c;
    return nullptr;
}

const Property* prop(const Component& c, const wchar_t* key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

std::int64_t num(const Component& c, const wchar_t* key) {
    const Property* p = prop(c, key);
    return p && std::holds_alternative<std::int64_t>(p->value) ? std::get<std::int64_t>(p->value) : -1;
}

ServicesInputs inputs(std::vector<ServiceSnapshot> scan, std::vector<ServiceEventGroup> events = {}) {
    ServicesInputs in;
    in.scan = std::move(scan);
    in.events = std::move(events);
    return in;
}

}  // namespace

TEST_CASE("services report: the roll-up counts services without listing the healthy ones") {
    std::vector<ServiceSnapshot> scan = {svc(L"A", L"Alpha", StartType::Automatic, RunState::Running),
                                         svc(L"B", L"Beta", StartType::Manual, RunState::Stopped),
                                         svc(L"C", L"Gamma", StartType::Automatic, RunState::Stopped, 0)};
    ServiceSnapshot user = svc(L"U_1a2b", L"User thing", StartType::Automatic, RunState::Stopped, 1067);
    user.perUserInstance = true;
    scan.push_back(user);
    scan.push_back(svc(L"X", L"Unreadable", StartType::Unknown, RunState::Running));
    scan.back().config = Result<ServiceConfig>::fail(L"Access is denied.");
    const auto cs = buildServicesComponents(inputs(scan));
    CHECK(cs.size() == 1);
    const Component* sum = find(cs, L"services/summary");
    CHECK(sum);
    if (!sum) return;
    CHECK(num(*sum, fact::kSvcTotal) == 4);  // the per-user instance is not counted
    CHECK(num(*sum, fact::kSvcAutomatic) == 2);
    CHECK(num(*sum, fact::kSvcUnreadable) == 1);
    CHECK(num(*sum, fact::kSvcEventCount) == 0);
}

TEST_CASE("services report: unreadable sources are unavailable with the reason") {
    ServicesInputs in;
    in.scan = Result<std::vector<ServiceSnapshot>>::fail(L"OpenSCManager: Access is denied.");
    in.events = Result<std::vector<ServiceEventGroup>>::fail(L"The System log could not be read.");
    const auto cs = buildServicesComponents(in);
    CHECK(cs.size() == 1);
    const Property* total = prop(cs[0], fact::kSvcTotal);
    CHECK(total && std::holds_alternative<Unavailable>(total->value));
    if (total) CHECK(std::get<Unavailable>(total->value).reason == L"OpenSCManager: Access is denied.");
    const Property* ev = prop(cs[0], fact::kSvcEventCount);
    CHECK(ev && std::holds_alternative<Unavailable>(ev->value));
}

TEST_CASE("services report: a stopped automatic service with an exit code gets its own component") {
    const auto cs = buildServicesComponents(inputs({svc(L"Acme", L"Acme Service", StartType::Automatic, RunState::Stopped, 1067)}));
    CHECK(cs.size() == 2);
    const Component* c = find(cs, serviceComponentId(L"Acme"));
    CHECK(c);
    if (!c) return;
    CHECK(c->name == L"Acme Service");
    CHECK(prop(*c, fact::kSvcAutoFailed));
    CHECK(num(*c, fact::kSvcExitCode) == 1067);
    CHECK(prop(*c, L"service.exit_text"));
}

TEST_CASE("services report: a disabled core service is flagged, a disabled ordinary one is not") {
    const auto cs = buildServicesComponents(inputs({svc(L"W32Time", L"Windows Time", StartType::Disabled, RunState::Stopped),
                                                    svc(L"Spooler", L"Print Spooler", StartType::Disabled, RunState::Stopped)}));
    CHECK(cs.size() == 2);
    const Component* c = find(cs, serviceComponentId(L"w32time"));  // ids ignore case
    CHECK(c);
    if (c) {
        CHECK(prop(*c, fact::kSvcCoreDisabled));
        CHECK(prop(*c, fact::kSvcCoreRole));
    }
    CHECK(!find(cs, serviceComponentId(L"Spooler")));
}

TEST_CASE("services report: only third-party services with a missing executable are flagged") {
    ServiceSnapshot gone = svc(L"Gone", L"Gone Service", StartType::Automatic, RunState::Stopped);
    gone.config->binary = BinaryCheck{BinaryState::Missing, L"C:\\Program Files\\Gone\\gone.exe", true};
    ServiceSnapshot disabled = svc(L"Off", L"Off Service", StartType::Disabled, RunState::Stopped);
    disabled.config->binary = BinaryCheck{BinaryState::Missing, L"C:\\Off\\off.exe", true};
    ServiceSnapshot inbox = svc(L"Inbox", L"Inbox Service", StartType::Manual, RunState::Stopped);
    inbox.config->binary = BinaryCheck{BinaryState::Missing, L"C:\\Windows\\System32\\x.exe", false};
    ServiceSnapshot unknown = svc(L"Unk", L"Unknown Service", StartType::Manual, RunState::Stopped);
    unknown.config->binary = BinaryCheck{BinaryState::Unknown, L"D:\\x.exe", true};
    const auto cs = buildServicesComponents(inputs({gone, disabled, inbox, unknown}));
    CHECK(cs.size() == 2);
    const Component* c = find(cs, serviceComponentId(L"Gone"));
    CHECK(c);
    if (!c) return;
    CHECK(prop(*c, fact::kSvcBinaryMissing));
    const Property* path = prop(*c, fact::kSvcBinary);
    CHECK(path && std::get<std::wstring>(path->value) == L"C:\\Program Files\\Gone\\gone.exe");
}

TEST_CASE("services report: event groups match services by display name and need two events to be listed") {
    ServiceEventGroup repeated;
    repeated.name = L"ACME SERVICE";
    repeated.crashes = 3;
    repeated.firstSeen = 1'700'000'000'000;
    repeated.lastSeen = 1'700'100'000'000;
    ServiceEventGroup once;
    once.name = L"Beta";
    once.crashes = 1;
    ServiceEventGroup orphan;  // a driver or a service that no longer exists
    orphan.name = L"Vanished Thing";
    orphan.startFailures = 2;
    const auto cs = buildServicesComponents(
        inputs({svc(L"Acme", L"Acme Service", StartType::Automatic, RunState::Running), svc(L"B", L"Beta", StartType::Manual, RunState::Stopped)},
               {repeated, once, orphan}));
    CHECK(cs.size() == 3);  // summary + Acme + the orphan; Beta had one event
    const Component* acme = find(cs, serviceComponentId(L"Acme"));
    CHECK(acme);
    if (acme) {
        CHECK(acme->name == L"Acme Service");
        CHECK(num(*acme, fact::kSvcCrashEvents) == 3);
        CHECK(num(*acme, fact::kSvcStartFailures) == 0);
        CHECK(num(*acme, fact::kSvcEventDays) == 30);
        CHECK(prop(*acme, L"service.last_event"));
    }
    const Component* gone = find(cs, serviceComponentId(L"Vanished Thing"));
    CHECK(gone);
    if (gone) {
        CHECK(gone->name == L"Vanished Thing");
        CHECK(!prop(*gone, fact::kSvcState));  // not known to the SCM: nothing invented
        CHECK(num(*gone, fact::kSvcStartFailures) == 2);
    }
    CHECK(num(*find(cs, L"services/summary"), fact::kSvcEventCount) == 6);
}

TEST_CASE("services report: component ids are stable and ignore case") {
    CHECK(serviceComponentId(L"WUAUSERV") == serviceComponentId(L"wuauserv"));
    CHECK(serviceComponentId(L"a") != serviceComponentId(L"b"));
    CHECK(serviceComponentId(L"a").size() == std::wstring(L"services/").size() + 16);
}

TEST_CASE("services report: every property key has a label") {
    for (const wchar_t* k : {L"service.name", L"service.exit_code", L"services.total", L"service.crash_events"})
        CHECK(propertyLabel(k) != k);
    CHECK(propertyLabel(L"something.else") == L"something.else");
}
