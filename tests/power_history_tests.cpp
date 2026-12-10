#include "core/cim.h"
#include "core/lifetime/power_history.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::lifetime;

namespace {

constexpr std::int64_t kMin = 60'000;
constexpr std::int64_t kHour = 60 * kMin;
constexpr std::int64_t kDay = 24 * kHour;

std::int64_t at(int y, int mo, int d, int h, int mi, int s = 0) {
    return ((daysFromCivil(y, mo, d) * 24 + h) * 60 + mi) * kMin + s * 1000;
}

events::EventRecord record(const wchar_t* provider, std::uint32_t id, std::int64_t when,
                           std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> data = {}) {
    events::EventRecord r;
    r.channel = L"System";
    r.provider = provider;
    r.eventId = id;
    r.timeUnixMs = when;
    for (const auto& [k, v] : data) r.data.emplace_back(k, v);
    return r;
}

// What Windows 10 logs for a full start: Kernel-Boot 27 (BootType 0), Kernel-General 12, EventLog 6005.
void coldBoot(std::vector<PowerMarker>& m, std::int64_t t) {
    m.push_back({t, MarkerKind::Start, StartHint::ColdBoot});
    m.push_back({t + 2'000, MarkerKind::Start, StartHint::ColdBoot});
    m.push_back({t + 40'000, MarkerKind::Start, StartHint::ColdBoot});
}
void fastBoot(std::vector<PowerMarker>& m, std::int64_t t) {
    m.push_back({t, MarkerKind::Start, StartHint::FastStartup});  // Kernel-Boot 27, BootType 1
    m.push_back({t + 1'000, MarkerKind::Start, StartHint::None});  // Kernel-Power 107
    m.push_back({t + 30'000, MarkerKind::Start, StartHint::None});  // Power-Troubleshooter 1
}
void shutdown(std::vector<PowerMarker>& m, std::int64_t t) {
    m.push_back({t - 20'000, MarkerKind::Stop});  // Kernel-Power 109
    m.push_back({t - 3'000, MarkerKind::Stop});   // EventLog 6006
    m.push_back({t, MarkerKind::Stop});           // Kernel-General 13
}

}  // namespace

TEST_CASE("power history: a wake event's SleepTime is the sleep's start") {
    const std::int64_t wake = at(2026, 12, 6, 9, 30, 12);
    const auto pt1 = record(L"Microsoft-Windows-Power-Troubleshooter", 1, wake,
                            {{L"SleepTime", L"2026-12-06T02:15:40.1234567Z"}, {L"WakeTime", L"2026-12-06T09:30:10.9876543Z"}});
    const auto m = sleepStartFromWake(pt1);
    CHECK(m && m->kind == MarkerKind::Stop && m->timeUnixMs == at(2026, 12, 6, 2, 15, 40) + 123);
    CHECK(!sleepStartFromWake(record(L"Microsoft-Windows-Kernel-Power", 107, wake, {{L"SleepTime", L"2026-12-06T02:15:40.1Z"}})));
    CHECK(!sleepStartFromWake(record(L"Microsoft-Windows-Power-Troubleshooter", 1, wake)));
    CHECK(!sleepStartFromWake(record(L"Microsoft-Windows-Power-Troubleshooter", 1, wake, {{L"SleepTime", L"not a time"}})));
    // After the wake, or more than a year before it: not believable.
    CHECK(!sleepStartFromWake(record(L"Microsoft-Windows-Power-Troubleshooter", 1, wake, {{L"SleepTime", L"2026-12-06T09:31:00Z"}})));
    CHECK(!sleepStartFromWake(record(L"Microsoft-Windows-Power-Troubleshooter", 1, wake, {{L"SleepTime", L"2025-01-01T00:00:00Z"}})));
}

TEST_CASE("power history: a wake event gives both its start and the sleep before it") {
    const std::int64_t wake = at(2026, 12, 6, 9, 30, 12);
    std::vector<PowerMarker> m;
    appendPowerMarkers(record(L"Microsoft-Windows-Power-Troubleshooter", 1, wake, {{L"SleepTime", L"2026-12-06T02:15:40Z"}}), m);
    CHECK(m.size() == 2 && m[0].kind == MarkerKind::Start && m[0].timeUnixMs == wake);
    CHECK(m.size() == 2 && m[1].kind == MarkerKind::Stop && m[1].timeUnixMs == at(2026, 12, 6, 2, 15, 40));
    m.clear();
    appendPowerMarkers(record(L"Microsoft-Windows-Kernel-Power", 42, wake), m);
    CHECK(m.size() == 1 && m[0].kind == MarkerKind::Stop);
    m.clear();
    appendPowerMarkers(record(L"Microsoft-Windows-Kernel-Power", 4, wake), m);
    CHECK(m.empty());
}

TEST_CASE("power history: a sleep known only from its wake event still ends the session") {
    // Boot, then a resume whose Kernel-Power 42 was never logged: without the wake's SleepTime the
    // first session had no end and its hours were dropped.
    const std::int64_t boot = at(2026, 12, 1, 8, 0);
    std::vector<PowerMarker> m;
    coldBoot(m, boot);
    const std::int64_t wake = boot + 10 * kHour;
    m.push_back({wake, MarkerKind::Start, StartHint::None});
    CHECK(buildPowerHistory(m, boot - kDay, wake + kHour, false).unknownEnds == 1);
    CHECK(buildPowerHistory(m, boot - kDay, wake + kHour, false).awakeMs == kHour);  // Only the ongoing session.

    m.push_back({boot + 6 * kHour, MarkerKind::Stop, StartHint::None});  // The wake event's SleepTime.
    const PowerHistory h = buildPowerHistory(m, boot - kDay, wake + kHour, false);
    CHECK(h.unknownEnds == 0);
    CHECK(h.awakeMs == 6 * kHour + kHour);
    CHECK(h.resumes == 1 && h.coldBoots == 1);
}

TEST_CASE("power history: classifies the start, stop and crash events") {
    const std::int64_t t = at(2026, 12, 1, 8, 0);
    const auto kg12 = classifyPowerEvent(record(L"Microsoft-Windows-Kernel-General", 12, t));
    CHECK(kg12 && kg12->kind == MarkerKind::Start && kg12->hint == StartHint::ColdBoot);
    const auto kb27 = classifyPowerEvent(record(L"Microsoft-Windows-Kernel-Boot", 27, t, {{L"BootType", L"1"}}));
    CHECK(kb27 && kb27->hint == StartHint::FastStartup);
    const auto kb27h = classifyPowerEvent(record(L"Microsoft-Windows-Kernel-Boot", 27, t, {{L"BootType", L"2"}}));
    CHECK(kb27h && kb27h->hint == StartHint::Hibernate);
    const auto kb27c = classifyPowerEvent(record(L"Microsoft-Windows-Kernel-Boot", 27, t, {{L"BootType", L"0"}}));
    CHECK(kb27c && kb27c->hint == StartHint::ColdBoot);
    CHECK(classifyPowerEvent(record(L"Microsoft-Windows-Kernel-Power", 107, t))->kind == MarkerKind::Start);
    CHECK(classifyPowerEvent(record(L"Microsoft-Windows-Kernel-Power", 42, t))->kind == MarkerKind::Stop);
    CHECK(classifyPowerEvent(record(L"Microsoft-Windows-Kernel-Power", 109, t))->kind == MarkerKind::Stop);
    CHECK(classifyPowerEvent(record(L"Microsoft-Windows-Kernel-Power", 41, t))->kind == MarkerKind::Crash);
    CHECK(classifyPowerEvent(record(L"EventLog", 6005, t))->kind == MarkerKind::Start);
    CHECK(classifyPowerEvent(record(L"EventLog", 6006, t))->kind == MarkerKind::Stop);
    CHECK(classifyPowerEvent(record(L"EventLog", 6008, t))->kind == MarkerKind::Crash);
    CHECK(classifyPowerEvent(record(L"Microsoft-Windows-Kernel-General", 13, t))->kind == MarkerKind::Stop);
    CHECK(classifyPowerEvent(record(L"Microsoft-Windows-Power-Troubleshooter", 1, t))->kind == MarkerKind::Start);
    CHECK(!classifyPowerEvent(record(L"Microsoft-Windows-Kernel-General", 1, t)));   // time change
    CHECK(!classifyPowerEvent(record(L"EventLog", 6013, t)));                        // daily uptime line
    CHECK(!classifyPowerEvent(record(L"Microsoft-Windows-Kernel-Power", 172, t)));
    CHECK(classifyPowerEvent(record(L"User32", 1074, t))->kind == MarkerKind::Stop);
    CHECK(powerHistoryQueries().size() == 6);
    for (const auto& q : powerHistoryQueries()) CHECK(std::wstring(q.channel) == L"System");
}

TEST_CASE("power history: a day with a full start, a sleep and a shutdown") {
    std::vector<PowerMarker> m;
    const std::int64_t boot = at(2026, 12, 1, 8, 0);
    coldBoot(m, boot);
    m.push_back({boot + 3 * kHour, MarkerKind::Stop});                         // Kernel-Power 42: sleep
    m.push_back({boot + 4 * kHour, MarkerKind::Start});                        // Kernel-Power 107: resume
    m.push_back({boot + 4 * kHour + 20'000, MarkerKind::Start});               // Power-Troubleshooter 1
    shutdown(m, boot + 6 * kHour);
    const auto h = buildPowerHistory(m, boot - kDay, boot + kDay, false);
    CHECK(h.coldBoots == 1);
    CHECK(h.fastStartupBoots == 0);
    CHECK(h.resumes == 1);
    CHECK(h.unknownEnds == 0);
    CHECK(h.sessions.size() == 2);
    CHECK(h.awakeMs == 5 * kHour);  // 3 h, then 2 h after the resume; the hour asleep is not counted.
    CHECK(h.lastPowerOnUnixMs && *h.lastPowerOnUnixMs == boot);
    CHECK(h.lastPowerOnKind == StartKind::ColdBoot);
}

TEST_CASE("power history: Fast Startup shutdowns and starts are told apart from full starts") {
    std::vector<PowerMarker> m;
    const std::int64_t d1 = at(2026, 11, 20, 9, 0);
    coldBoot(m, d1);
    m.push_back({d1 + 8 * kHour, MarkerKind::Stop});  // Kernel-Power 42 for the hybrid shutdown
    const std::int64_t d2 = d1 + kDay;
    fastBoot(m, d2);
    const auto h = buildPowerHistory(m, d1 - kHour, d2 + 2 * kHour, false);
    CHECK(h.coldBoots == 1);
    CHECK(h.fastStartupBoots == 1);
    CHECK(h.resumes == 0);
    CHECK(h.boots() == 2);
    CHECK(h.awakeMs == 10 * kHour);  // 8 h on day 1, plus the ongoing 2 h.
    CHECK(h.sessions.back().ongoing);
    CHECK(h.lastPowerOnUnixMs && *h.lastPowerOnUnixMs == d2);
    CHECK(h.lastPowerOnKind == StartKind::FastStartup);
}

// Shape of the real report's 2026-12-04 restart: a Kernel-Power 41 logged 9 s *before* the boot's
// own Kernel-General 12 timestamp would be impossible, so the crash marker sits between the boot's
// start markers. It must not split the boot into two, and the crashed session's time is unknown.
TEST_CASE("power history: an unexpected shutdown leaves the session's end unknown") {
    std::vector<PowerMarker> m;
    const std::int64_t prev = at(2026, 12, 3, 18, 0);
    coldBoot(m, prev);
    const std::int64_t boot = at(2026, 12, 4, 15, 24, 27);
    m.push_back({boot, MarkerKind::Start, StartHint::ColdBoot});       // Kernel-Boot 27
    m.push_back({boot + 1'000, MarkerKind::Crash});                    // Kernel-Power 41
    m.push_back({boot + 2'000, MarkerKind::Start, StartHint::ColdBoot});  // Kernel-General 12
    m.push_back({boot + 9'000, MarkerKind::Crash});                    // EventLog 6008
    m.push_back({boot + 10'000, MarkerKind::Start, StartHint::ColdBoot});  // EventLog 6005
    const std::int64_t now = at(2026, 12, 8, 22, 0);
    const auto h = buildPowerHistory(m, prev - kDay, now, false);
    CHECK(h.coldBoots == 2);
    CHECK(h.unknownEnds == 1);
    CHECK(h.crashMarkers == 1);
    CHECK(h.sessions.size() == 1);  // Only the current one; the crashed session has no end.
    CHECK(h.awakeMs == now - boot);
}

TEST_CASE("power history: starts that follow a start closely are told from long sessions with no end") {
    std::vector<PowerMarker> m;
    const std::int64_t t = at(2026, 12, 1, 8, 0);
    coldBoot(m, t);
    m.push_back({t + 2 * kHour, MarkerKind::Start, StartHint::None});             // Wake 1: the boot had no recorded stop.
    m.push_back({t + 2 * kHour + 9 * 60'000, MarkerKind::Start, StartHint::None});  // 9 minutes later, still no stop.
    m.push_back({t + 7 * kHour, MarkerKind::Start, StartHint::None});             // 4 h 51 min later.
    const auto h = buildPowerHistory(m, t - kDay, t + 8 * kHour, false);
    CHECK(h.unknownEnds == 3);
    CHECK(h.unknownEndsShort == 1);
}

TEST_CASE("power history: unknown ends report their median and total gap, stops with no start are counted") {
    std::vector<PowerMarker> m;
    const std::int64_t t = at(2026, 12, 1, 8, 0);
    coldBoot(m, t);
    m.push_back({t + 1 * kHour, MarkerKind::Start, StartHint::None});  // Boot had no stop: gap 1 h.
    m.push_back({t + 4 * kHour, MarkerKind::Start, StartHint::None});  // Gap 3 h.
    m.push_back({t + 10 * kHour, MarkerKind::Start, StartHint::None});  // Gap 6 h.
    m.push_back({t + 11 * kHour, MarkerKind::Stop});
    m.push_back({t + 12 * kHour, MarkerKind::Stop});  // A second stop with nothing running.
    const auto h = buildPowerHistory(m, t - kDay, t + 13 * kHour, false);
    CHECK(h.unknownEnds == 3);
    CHECK(h.unknownEndMedianMs == 3 * kHour);
    CHECK(h.unknownEndSpanMs == 10 * kHour);
    CHECK(h.stopsWhileOff == 1);
}

TEST_CASE("power history: tallyPowerEvent counts each kind of record and the usable SleepTimes") {
    std::vector<std::pair<std::wstring, std::size_t>> c;
    const std::int64_t wake = at(2026, 12, 6, 9, 30, 12);
    tallyPowerEvent(record(L"Microsoft-Windows-Kernel-Power", 107, wake), c);
    tallyPowerEvent(record(L"Microsoft-Windows-Kernel-Power", 107, wake + 1000), c);
    tallyPowerEvent(record(L"Microsoft-Windows-Power-Troubleshooter", 1, wake, {{L"SleepTime", L"2026-12-06T02:15:40.1Z"}}), c);
    tallyPowerEvent(record(L"Microsoft-Windows-Power-Troubleshooter", 1, wake, {{L"SleepTime", L"garbage"}}), c);
    tallyPowerEvent(record(L"EventLog", 6005, wake), c);
    const auto count = [&](const wchar_t* label) {
        for (const auto& [name, n] : c)
            if (name == label) return n;
        return std::size_t{0};
    };
    CHECK(count(L"Kernel-Power 107") == 2);
    CHECK(count(L"Power-Troubleshooter 1") == 2);
    CHECK(count(L"Power-Troubleshooter 1 (usable SleepTime)") == 1);
    CHECK(count(L"EventLog 6005") == 1);
}

TEST_CASE("power history: a log that begins mid-session counts from the window start") {
    std::vector<PowerMarker> m;
    const std::int64_t window = at(2026, 9, 1, 12, 0);
    shutdown(m, window + 2 * kHour);
    coldBoot(m, window + kDay);
    const std::int64_t now = window + kDay + 3 * kHour;
    const auto h = buildPowerHistory(m, window, now, false);
    CHECK(h.sessions.size() == 2);
    CHECK(h.sessions.front().startsAtWindow);
    CHECK(h.awakeMs == 5 * kHour);
    // Clipping: since a point inside the first session.
    CHECK(awakeMsSince(h, window + kHour) == 4 * kHour);
    CHECK(awakeMsSince(h, window + kDay + kHour) == 2 * kHour);
    CHECK(awakeMsSince(h, now + kHour) == 0);
}

TEST_CASE("power history: markers outside the window and repeated stops are ignored") {
    std::vector<PowerMarker> m;
    const std::int64_t window = at(2026, 10, 1, 0, 0);
    coldBoot(m, window - kDay);  // Before the log's oldest record (a clock change): ignored.
    coldBoot(m, window + kHour);
    m.push_back({window + 2 * kHour, MarkerKind::Stop});
    m.push_back({window + 3 * kHour, MarkerKind::Stop});  // A second stop while already off.
    const auto h = buildPowerHistory(m, window, window + 5 * kHour, false);
    CHECK(h.coldBoots == 1);
    CHECK(h.awakeMs == kHour);
    const auto empty = buildPowerHistory({}, window, window + kHour, true);
    CHECK(empty.sessions.empty());
    CHECK(empty.boots() == 0);
    CHECK(empty.capped);
    CHECK(!empty.lastPowerOnUnixMs);
}

TEST_CASE("power history: a resume from hibernation counts as a resume, not a power-on") {
    std::vector<PowerMarker> m;
    const std::int64_t t = at(2026, 11, 2, 10, 0);
    coldBoot(m, t);
    m.push_back({t + kHour, MarkerKind::Stop});
    m.push_back({t + 5 * kHour, MarkerKind::Start, StartHint::Hibernate});
    m.push_back({t + 5 * kHour + 1'000, MarkerKind::Start});
    const auto h = buildPowerHistory(m, t - kHour, t + 6 * kHour, false);
    CHECK(h.coldBoots == 1);
    CHECK(h.resumes == 1);
    CHECK(*h.lastPowerOnUnixMs == t);
    CHECK(h.awakeMs == 2 * kHour);
}
