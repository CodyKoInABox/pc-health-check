#include "core/services/service_events.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::services;

namespace {

constexpr std::int64_t kDay = 86'400'000;
constexpr std::int64_t kNow = 1'800'000'000'000;

events::EventRecord record(std::uint32_t id, std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> data,
                           const wchar_t* provider = L"Service Control Manager", std::int64_t at = kNow) {
    events::EventRecord r;
    r.channel = L"System";
    r.provider = provider;
    r.eventId = id;
    r.timeUnixMs = at;
    for (const auto& [k, v] : data) r.data.emplace_back(k, v);
    return r;
}

ServiceEvent ev(ServiceEventKind kind, const wchar_t* name, std::int64_t ago) {
    return {kind, name, kNow - ago, 0};
}

}  // namespace

TEST_CASE("service events: crashes and start failures are classified with the right name parameter") {
    const auto crash = classifyServiceEvent(record(7031, {{L"param1", L"Acme Updater"}, {L"param2", L"1"}}));
    CHECK(crash && crash->kind == ServiceEventKind::Crash && crash->name == L"Acme Updater");
    const auto crash2 = classifyServiceEvent(record(7034, {{L"param1", L"Acme Updater"}, {L"param2", L"2"}}));
    CHECK(crash2 && crash2->kind == ServiceEventKind::Crash);
    const auto fail = classifyServiceEvent(record(7000, {{L"param1", L"Acme Updater"}, {L"param2", L"%%1275"}}));
    CHECK(fail && fail->kind == ServiceEventKind::StartFailure && fail->name == L"Acme Updater");
    const auto err = classifyServiceEvent(record(7023, {{L"param1", L"Acme Updater"}}));
    CHECK(err && err->kind == ServiceEventKind::StartFailure);
    // 7009: the timeout comes first, the name second.
    const auto timeout = classifyServiceEvent(record(7009, {{L"param1", L"30000"}, {L"param2", L"Acme Updater"}}));
    CHECK(timeout && timeout->kind == ServiceEventKind::StartFailure && timeout->name == L"Acme Updater");
}

TEST_CASE("service events: other providers, other ids and nameless records are ignored") {
    CHECK(!classifyServiceEvent(record(7031, {{L"param1", L"X"}}, L"Some Other Source")));
    CHECK(!classifyServiceEvent(record(7036, {{L"param1", L"X"}, {L"param2", L"stopped"}})));  // state change, not a failure
    CHECK(!classifyServiceEvent(record(7031, {})));
    CHECK(!classifyServiceEvent(record(7031, {{L"param1", L"   "}})));
    CHECK(!classifyServiceEvent(record(7009, {{L"param1", L"30000"}})));  // name is param2
    CHECK(classifyServiceEvent(record(7031, {{L"param1", L"X"}}, L"service control manager")));
}

TEST_CASE("service events: the query selects the five ids from the Service Control Manager") {
    const std::wstring q = serviceEventQuery(30);
    for (const wchar_t* id : {L"EventID=7000", L"EventID=7009", L"EventID=7023", L"EventID=7031", L"EventID=7034"})
        CHECK(q.find(id) != std::wstring::npos);
    CHECK(q.find(L"@Name='Service Control Manager'") != std::wstring::npos);
    CHECK(q.find(L"2592000000") != std::wstring::npos);  // 30 days in ms
}

TEST_CASE("service events: grouped per service, case-insensitively, inside the window") {
    const std::vector<ServiceEvent> events = {
        ev(ServiceEventKind::Crash, L"Acme Updater", 1 * kDay),
        ev(ServiceEventKind::Crash, L"ACME UPDATER", 2 * kDay),
        ev(ServiceEventKind::StartFailure, L"Acme Updater", 5 * kDay),
        ev(ServiceEventKind::Crash, L"Old Thing", 31 * kDay),  // outside 30 days
        ev(ServiceEventKind::StartFailure, L"Other", 3 * kDay),
    };
    const auto groups = groupServiceEvents(events, kNow);
    CHECK(groups.size() == 2);
    if (groups.size() != 2) return;
    CHECK(groups[0].name == L"Acme Updater");  // the most recent spelling
    CHECK(groups[0].crashes == 2 && groups[0].startFailures == 1 && groups[0].total() == 3);
    CHECK(groups[0].firstSeen == kNow - 5 * kDay && groups[0].lastSeen == kNow - 1 * kDay);
    CHECK(groups[1].name == L"Other" && groups[1].startFailures == 1);
}

TEST_CASE("service events: events dated after now still count, and ties sort by name") {
    const std::vector<ServiceEvent> events = {
        {ServiceEventKind::Crash, L"B", kNow + kDay, 7034},
        {ServiceEventKind::Crash, L"A", kNow - kDay, 7034},
    };
    const auto groups = groupServiceEvents(events, kNow);
    CHECK(groups.size() == 2);
    if (groups.size() == 2) CHECK(groups[0].name == L"A");
    CHECK(groupServiceEvents({}, kNow).empty());
}
