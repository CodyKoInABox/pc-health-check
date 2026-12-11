#include "core/rules/stability.h"
#include "core/rules/storage.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

Component events(std::initializer_list<Kv> facts) { return component(Category::Stability, L"Event log", facts); }

Status statusOf(std::initializer_list<Kv> facts, const wchar_t* ruleId) {
    std::vector<Finding> out;
    evaluateStability(reportOf({events(facts)}), out);
    const Finding* f = find(out, ruleId);
    return f ? f->status : Status::Unavailable;
}

}  // namespace

TEST_CASE("stability: WHEA hardware errors are confirmed from the first one") {
    CHECK(statusOf({{fact::kEventsWhea, i(0)}}, L"stability.whea") == Status::Ok);
    CHECK(statusOf({{fact::kEventsWhea, i(1)}}, L"stability.whea") == Status::Confirmed);
}

TEST_CASE("stability: blue screens and shutdowns escalate with repetition") {
    CHECK(statusOf({{fact::kEventsBugchecks, i(0)}}, L"stability.bugchecks") == Status::Ok);
    CHECK(statusOf({{fact::kEventsBugchecks, i(1)}}, L"stability.bugchecks") == Status::Possible);
    CHECK(statusOf({{fact::kEventsBugchecks, i(2)}}, L"stability.bugchecks") == Status::Possible);
    CHECK(statusOf({{fact::kEventsBugchecks, i(3)}}, L"stability.bugchecks") == Status::Confirmed);
    CHECK(statusOf({{fact::kEventsUnexpectedShutdowns, i(1)}}, L"stability.unexpected-shutdowns") == Status::Possible);
    CHECK(statusOf({{fact::kEventsUnexpectedShutdowns, i(5)}}, L"stability.unexpected-shutdowns") == Status::Confirmed);
}

TEST_CASE("stability: unexpected shutdowns list the common causes without claiming one") {
    std::vector<Finding> out;
    evaluateStability(reportOf({events({{fact::kEventsUnexpectedShutdowns, i(3)}})}), out);
    const Finding* f = find(out, L"stability.unexpected-shutdowns");
    CHECK(f && f->status == Status::Confirmed);
    if (!f) return;
    for (const wchar_t* cause : {L"power outage", L"held power button", L"forced reset", L"freeze or crash", L"overheating"})
        CHECK(f->explanation.find(cause) != std::wstring::npos);
    CHECK(f->explanation.find(L"point to power, cooling or hardware faults") == std::wstring::npos);
    CHECK(f->recommendation.find(L"If you know the power went out") != std::wstring::npos);
    CHECK(f->recommendation.find(L"UPS (battery backup)") != std::wstring::npos);
}

TEST_CASE("stability: disk errors alone stay at possible however many there are") {
    CHECK(statusOf({{fact::kEventsDiskErrors, i(500)}}, L"stability.disk-errors") == Status::Possible);
}

TEST_CASE("stability: file system corruption is confirmed, GPU resets escalate") {
    CHECK(statusOf({{fact::kEventsFsCorruption, i(1)}}, L"stability.filesystem-corruption") == Status::Confirmed);
    CHECK(statusOf({{fact::kEventsGpuResets, i(1)}}, L"stability.gpu-resets") == Status::Possible);
    CHECK(statusOf({{fact::kEventsGpuResets, i(3)}}, L"stability.gpu-resets") == Status::Confirmed);
}

TEST_CASE("stability: the title says how far back the counts go") {
    std::vector<Finding> out;
    evaluateStability(reportOf({events({{fact::kEventsBugchecks, i(2)}, {fact::kEventsWindowDays, i(30)}})}), out);
    CHECK(out[0].title == L"2 blue screen(s) in the last 30 days");
    CHECK(out[0].evidence.size() == 2);
    std::vector<Finding> noWindow;
    evaluateStability(reportOf({events({{fact::kEventsBugchecks, i(2)}})}), noWindow);
    CHECK(noWindow[0].title.find(L"in the scanned period") != std::wstring::npos);
}

TEST_CASE("stability: an unavailable event log is reported, not treated as zero events") {
    std::vector<Finding> out;
    evaluateStability(reportOf({events({{fact::kEventsBugchecks, na(L"event log access denied")}})}), out);
    CHECK(out.size() == 1);
    CHECK(out[0].status == Status::Unavailable);
}

TEST_CASE("correlation: disk errors plus drive-reported damage become confirmed") {
    Report r = reportOf({events({{fact::kEventsDiskErrors, i(4)}}),
                         component(Category::Storage, L"Disk 1", {{fact::kAtaReallocatedSectors, i(24)}})});
    std::vector<Finding> out;
    evaluateStorage(r, out);
    evaluateStability(r, out);
    evaluateCorrelations(r, out);
    const Finding* c = find(out, L"stability.correlation.disk-errors-and-drive-damage");
    CHECK(c && c->status == Status::Confirmed);
    CHECK(c->evidence.size() >= 2);
}

TEST_CASE("correlation: disk errors alone, or damage alone, do not correlate") {
    Report onlyEvents = reportOf({events({{fact::kEventsDiskErrors, i(4)}})});
    std::vector<Finding> a;
    evaluateStability(onlyEvents, a);
    evaluateCorrelations(onlyEvents, a);
    CHECK(find(a, L"stability.correlation.disk-errors-and-drive-damage") == nullptr);

    Report onlyDrive = reportOf({events({{fact::kEventsDiskErrors, i(0)}}),
                                 component(Category::Storage, L"Disk 1", {{fact::kAtaReallocatedSectors, i(24)}})});
    std::vector<Finding> b;
    evaluateStorage(onlyDrive, b);
    evaluateStability(onlyDrive, b);
    evaluateCorrelations(onlyDrive, b);
    CHECK(find(b, L"stability.correlation.disk-errors-and-drive-damage") == nullptr);
}

TEST_CASE("correlation: a healthy drive does not confirm disk errors") {
    Report r = reportOf({events({{fact::kEventsDiskErrors, i(4)}}),
                         component(Category::Storage, L"Disk 1", {{fact::kAtaReallocatedSectors, i(0)}, {fact::kSmartOverallPassed, b(true)}})});
    std::vector<Finding> out;
    evaluateStorage(r, out);
    evaluateStability(r, out);
    evaluateCorrelations(r, out);
    CHECK(find(out, L"stability.correlation.disk-errors-and-drive-damage") == nullptr);
}

TEST_CASE("stability: every emitted rule id is in the rule table") {
    Report r = reportOf({events({{fact::kEventsWhea, i(1)}, {fact::kEventsBugchecks, i(1)}, {fact::kEventsUnexpectedShutdowns, i(1)},
                                 {fact::kEventsDiskErrors, i(1)}, {fact::kEventsFsCorruption, i(1)}, {fact::kEventsGpuResets, i(1)},
                                 {fact::kEventsWheaCorrected, i(1)}, {fact::kEventsAppCrashes, i(1)}, {fact::kEventsAppHangs, i(1)},
                                 {fact::kEventsReliabilityIndex, d(5.0)}}),
                         component(Category::Storage, L"D", {{fact::kAtaReallocatedSectors, i(1)}})});
    std::vector<Finding> out;
    evaluateStorage(r, out);
    evaluateStability(r, out);
    evaluateCorrelations(r, out);
    std::size_t mine = 0;
    for (const Finding& f : out) {
        if (f.category != Category::Stability) continue;
        ++mine;
        bool known = false;
        for (const RuleInfo& rule : stabilityRules()) known = known || f.ruleId == rule.id;
        CHECK(known);
    }
    CHECK(mine == stabilityRules().size());
}

TEST_CASE("stability: detail properties of a count become evidence") {
    const Component c = events({{fact::kEventsBugchecks, i(1)},
                                {L"events.bugchecks.recent.1", t(L"2026-12-01 10:22 UTC: Stop code 0x9F")},
                                {L"events.bugchecks.count_90d", i(2)},
                                {L"events.bugchecksX", t(L"not mine")}});
    std::vector<Finding> out;
    evaluateStability(reportOf({c}), out);
    const Finding* f = find(out, L"stability.bugchecks");
    CHECK(f != nullptr);
    bool recent = false, count = false, foreign = false;
    for (const Evidence& e : f->evidence) {
        recent |= e.detail == L"2026-12-01 10:22 UTC: Stop code 0x9F";
        count |= e.detail == L"events.bugchecks.count_90d = 2";
        foreign |= e.detail == L"not mine";
    }
    CHECK(recent && count && !foreign);
}

TEST_CASE("stability: corrected hardware errors are info until frequent") {
    CHECK(statusOf({{fact::kEventsWheaCorrected, i(0)}}, L"stability.whea-corrected") == Status::Ok);
    CHECK(statusOf({{fact::kEventsWheaCorrected, i(1)}}, L"stability.whea-corrected") == Status::Info);
    CHECK(statusOf({{fact::kEventsWheaCorrected, i(9)}}, L"stability.whea-corrected") == Status::Info);
    CHECK(statusOf({{fact::kEventsWheaCorrected, i(10)}}, L"stability.whea-corrected") == Status::Possible);
    CHECK(statusOf({{fact::kEventsWheaCorrected, i(500)}}, L"stability.whea-corrected") == Status::Possible);
}

TEST_CASE("stability: application crashes and hangs are reported, never judged") {
    CHECK(statusOf({{fact::kEventsAppCrashes, i(0)}}, L"stability.app-crashes") == Status::Ok);
    CHECK(statusOf({{fact::kEventsAppCrashes, i(40)}}, L"stability.app-crashes") == Status::Info);
    CHECK(statusOf({{fact::kEventsAppHangs, i(2)}}, L"stability.app-hangs") == Status::Info);
}

TEST_CASE("stability: reliability index is information, or could-not-verify") {
    std::vector<Finding> out;
    evaluateStability(reportOf({events({{fact::kEventsReliabilityIndex, d(6.5)}})}), out);
    const Finding* f = find(out, L"stability.reliability-index");
    CHECK(f && f->status == Status::Info);
    CHECK(f && f->title == L"Reliability Monitor stability index: 6.5 of 10");
    CHECK(statusOf({{fact::kEventsReliabilityIndex, na(L"Reliability Monitor has no data")}},
                   L"stability.reliability-index") == Status::Unavailable);
    CHECK(statusOf({}, L"stability.reliability-index") == Status::Unavailable);  // Missing: no finding at all.
}
