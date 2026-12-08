#include "core/events/aggregate.h"
#include "core/events/stability_report.h"
#include "core/rules/facts.h"
#include "core/rules/rules.h"
#include "event_fixtures.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::events;
namespace fact = pchc::rules::fact;

namespace {

constexpr std::int64_t kNow = 1'796'200'000'000;  // 2026-12-01 ~22:13 UTC.

ClassifiedEvent fromXml(const std::wstring& xml) {
    const auto r = parseEventXml(xml);
    CHECK(r.ok());
    const auto e = classify(*r);
    CHECK(e.has_value());
    return e ? *e : ClassifiedEvent{};
}

const Component* byId(const std::vector<Component>& cs, std::wstring_view id) {
    for (const Component& c : cs)
        if (c.id == id) return &c;
    return nullptr;
}

const Property* propOf(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

std::int64_t intOf(const Component& c, std::wstring_view key) {
    const Property* p = propOf(c, key);
    const auto* v = p ? std::get_if<std::int64_t>(&p->value) : nullptr;
    return v ? *v : -1;
}

StabilityInputs sample() {
    StabilityInputs in;
    in.nowMs = kNow;
    LogScan system{L"System", std::nullopt, {}, false};
    // One blue screen seen as 41 + 1001 + 6008, two days ago.
    system.events.push_back(fromXml(test::kernelPower41(L"2026-11-29T09:00:00.0000000Z", L"159")));
    system.events.push_back(fromXml(test::bugCheck1001(L"2026-11-29T09:01:10.0000000Z", L"0x0000009f (0x3, 0, 0, 0)")));
    system.events.push_back(fromXml(test::classic(L"EventLog", 6008, 2, L"2026-11-29T09:00:30.0000000Z")));
    // Corrected WHEA, and a disk error 60 days ago (outside 30, inside 90).
    system.events.push_back(fromXml(test::whea(L"2026-11-20T10:00:00.0000000Z", 19, 3, L"1")));
    system.events.push_back(fromXml(test::classic(L"disk", 7, 2, L"2026-10-02T10:00:00.0000000Z")));
    in.logs.push_back(std::move(system));
    LogScan app{L"Application", std::nullopt, {}, false};
    app.events.push_back(fromXml(test::classic(L"Application Error", 1000, 2, L"2026-11-30T12:00:00.0000000Z",
                                               L"Application", L"game.exe")));
    in.logs.push_back(std::move(app));
    return in;
}

}  // namespace

TEST_CASE("stability report: counts, 90-day details and incidents from event XML") {
    const auto cs = buildStabilityComponents(sample());
    const Component* ev = byId(cs, kEventsComponentId);
    CHECK(ev != nullptr);
    if (!ev) return;
    CHECK(ev->category == Category::Stability);
    CHECK(intOf(*ev, fact::kEventsWindowDays) == 30);
    CHECK(intOf(*ev, fact::kEventsBugchecks) == 1);
    CHECK(intOf(*ev, fact::kEventsUnexpectedShutdowns) == 0);
    CHECK(intOf(*ev, fact::kEventsWhea) == 0);
    CHECK(intOf(*ev, fact::kEventsWheaCorrected) == 1);
    CHECK(intOf(*ev, fact::kEventsDiskErrors) == 0);
    CHECK(intOf(*ev, L"events.disk_errors.count_90d") == 1);
    CHECK(intOf(*ev, fact::kEventsAppCrashes) == 1);
    CHECK(propOf(*ev, L"events.bugchecks.recent.1") != nullptr);
    CHECK(propOf(*ev, L"events.bugchecks.recent.2") == nullptr);
    const Property* codes = propOf(*ev, L"events.bugchecks.stop_codes");
    CHECK(codes && std::get<std::wstring>(codes->value) == L"0x0000009F (DRIVER_POWER_STATE_FAILURE)");
    CHECK(propOf(*ev, fact::kEventsReliabilityIndex) == nullptr);  // Not read: missing, not invented.

    // Newest first: app crash, blue screen, WHEA, disk error.
    const Component* first = byId(cs, std::wstring(kIncidentIdPrefix) + L"1");
    CHECK(first && first->name == L"App crash");
    const Component* second = byId(cs, std::wstring(kIncidentIdPrefix) + L"2");
    CHECK(second && second->name == L"Bug check");
    CHECK(second && propOf(*second, L"also_logged") != nullptr);
    CHECK(byId(cs, std::wstring(kIncidentIdPrefix) + L"4") != nullptr);
    CHECK(byId(cs, std::wstring(kIncidentIdPrefix) + L"5") == nullptr);
    CHECK(byId(cs, kDumpsComponentId) == nullptr);  // Dumps not scanned: no component.
}

TEST_CASE("stability report: an unreadable log makes its counts unavailable, with the reason") {
    StabilityInputs in = sample();
    in.logs[0].error = L"Access is denied.";
    in.logs[0].events.clear();
    const auto cs = buildStabilityComponents(in);
    const Component* ev = byId(cs, kEventsComponentId);
    CHECK(ev != nullptr);
    if (!ev) return;
    const Property* p = propOf(*ev, fact::kEventsBugchecks);
    const auto* u = p ? std::get_if<Unavailable>(&p->value) : nullptr;
    CHECK(u && u->reason == L"Could not read the System event log: Access is denied.");
    CHECK(intOf(*ev, fact::kEventsAppCrashes) == 1);  // The Application log still counts.

    const Report r = test::reportOf(cs);
    const auto findings = rules::evaluateRules(r);
    const Finding* f = test::find(findings, L"stability.bugchecks");
    CHECK(f && f->status == Status::Unavailable);
}

TEST_CASE("stability report: end to end, the rules see a blue screen and a corrected error") {
    const Report r = test::reportOf(buildStabilityComponents(sample()));
    const auto findings = rules::evaluateRules(r);
    const Finding* bsod = test::find(findings, L"stability.bugchecks");
    CHECK(bsod && bsod->status == Status::Possible);
    bool quoted = false;
    for (const Evidence& e : bsod ? bsod->evidence : std::vector<Evidence>{})
        quoted |= e.detail.find(L"DRIVER_POWER_STATE_FAILURE") != std::wstring::npos;
    CHECK(quoted);
    CHECK(test::find(findings, L"stability.whea")->status == Status::Ok);
    CHECK(test::find(findings, L"stability.whea-corrected")->status == Status::Info);
    CHECK(test::find(findings, L"stability.disk-errors")->status == Status::Ok);
    CHECK(test::find(findings, L"stability.unexpected-shutdowns")->status == Status::Ok);
}

TEST_CASE("stability report: capped scans, reliability and dumps") {
    StabilityInputs in = sample();
    in.logs[0].capped = true;
    in.reliability = ReliabilityReading{std::nullopt, 6.4321, kNow - 3'600'000};
    in.minidumps = DumpScan{L"C:\\Windows\\Minidump", std::nullopt,
                            {{L"C:\\Windows\\Minidump\\112926-1-01.dmp", kNow - 2 * kDayMs, 1'500'000, 0x9Fu, L""},
                             {L"C:\\Windows\\Minidump\\old.dmp", kNow - 50 * kDayMs, 700'000, std::nullopt,
                              L"Dump header has no bug check code (incomplete dump)"}}};
    in.memoryDump = DumpScan{L"C:\\Windows\\MEMORY.DMP", std::nullopt, {}};
    const auto cs = buildStabilityComponents(in);
    const Component* ev = byId(cs, kEventsComponentId);
    CHECK(ev && propOf(*ev, L"events.scan_note.System") != nullptr);
    const Property* rel = ev ? propOf(*ev, fact::kEventsReliabilityIndex) : nullptr;
    CHECK(rel && std::get<double>(rel->value) == 6.4);
    const Component* dumps = byId(cs, kDumpsComponentId);
    CHECK(dumps && intOf(*dumps, L"dumps.minidumps") == 2);
    CHECK(dumps && std::get<std::wstring>(propOf(*dumps, L"dumps.memory_dmp")->value) == L"Not present");
    const Component* newest = byId(cs, std::wstring(kDumpFileIdPrefix) + L"1");
    CHECK(newest && newest->name == L"112926-1-01.dmp");
    CHECK(newest && std::get<std::wstring>(propOf(*newest, L"bugcheck_code")->value) ==
                        L"0x0000009F (DRIVER_POWER_STATE_FAILURE)");
    const Component* old = byId(cs, std::wstring(kDumpFileIdPrefix) + L"2");
    CHECK(old && std::holds_alternative<Unavailable>(propOf(*old, L"bugcheck_code")->value));

    in.minidumps->error = L"Access is denied.";
    in.minidumps->files.clear();
    const auto denied = buildStabilityComponents(in);
    const Component* d2 = byId(denied, kDumpsComponentId);
    CHECK(d2 && std::holds_alternative<Unavailable>(propOf(*d2, L"dumps.minidumps")->value));
}
