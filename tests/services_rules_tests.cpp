#include "core/rules/facts.h"
#include "core/rules/rules.h"
#include "core/rules/services.h"
#include "core/services/services_report.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

constexpr Status kNone = static_cast<Status>(255);

Component svcComponent(std::initializer_list<Kv> facts, const wchar_t* name = L"Acme Service") {
    Component c = component(Category::Configuration, name, facts);
    c.id = services::serviceComponentId(name);
    return c;
}

const Finding* run(std::initializer_list<Kv> facts, const wchar_t* id, std::vector<Finding>& keep) {
    keep = evaluateRules(reportOf({svcComponent(facts)}));
    return find(keep, id);
}

Status status(std::initializer_list<Kv> facts, const wchar_t* id) {
    std::vector<Finding> keep;
    const Finding* f = run(facts, id, keep);
    return f ? f->status : kNone;
}

Component summary(std::initializer_list<Kv> facts) {
    Component c = component(Category::Configuration, L"Services", facts);
    c.id = L"services/summary";
    return c;
}

}  // namespace

TEST_CASE("service rules: a stopped automatic service with an error is possible, with the exit code in the title") {
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kSvcAutoFailed, b(true)}, {fact::kSvcExitCode, i(1067)}, {L"service.exit_text", t(L"The process terminated unexpectedly.")}},
                           L"services.auto-stopped", keep);
    CHECK(f && f->status == Status::Possible);
    if (!f) return;
    CHECK(f->title == L"Acme Service is set to start automatically but is stopped (exit code 1067)");
    CHECK(f->tags.has(Tag::Maintenance));
    CHECK(f->explanation.find(L"The process terminated unexpectedly.") != std::wstring::npos);
    CHECK(!f->evidence.empty());
    CHECK(status({}, L"services.auto-stopped") == kNone);
    CHECK(status({{fact::kSvcState, t(L"Stopped")}, {fact::kSvcStartType, t(L"Automatic")}}, L"services.auto-stopped") == kNone);  // state alone: nothing
}

TEST_CASE("service rules: repeated failure events are possible, fewer are information") {
    CHECK(status({{fact::kSvcCrashEvents, i(3)}, {fact::kSvcStartFailures, i(0)}}, L"services.crash-events") == Status::Possible);
    CHECK(status({{fact::kSvcCrashEvents, i(2)}, {fact::kSvcStartFailures, i(1)}}, L"services.crash-events") == Status::Possible);  // grouped per service
    CHECK(status({{fact::kSvcCrashEvents, i(1)}, {fact::kSvcStartFailures, i(1)}}, L"services.crash-events") == Status::Info);
    CHECK(status({{fact::kSvcCrashEvents, i(0)}, {fact::kSvcStartFailures, i(0)}}, L"services.crash-events") == kNone);
    CHECK(status({}, L"services.crash-events") == kNone);
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kSvcCrashEvents, i(4)}, {fact::kSvcStartFailures, i(2)}, {fact::kSvcEventDays, i(30)}}, L"services.crash-events", keep);
    CHECK(f);
    if (f) CHECK(f->title == L"Acme Service crashed 4 times and failed to start or stopped with an error 2 times in the last 30 days");
}

TEST_CASE("service rules: a disabled core service is possible and says what stops working") {
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kSvcCoreDisabled, b(true)}, {fact::kSvcCoreRole, t(L"the clock is not kept in sync")}}, L"services.core-disabled", keep);
    CHECK(f && f->status == Status::Possible);
    if (!f) return;
    CHECK(f->tags.has(Tag::Misconfiguration));
    CHECK(f->explanation.find(L"the clock is not kept in sync") != std::wstring::npos);
    CHECK(status({}, L"services.core-disabled") == kNone);
}

TEST_CASE("service rules: a missing program is possible and the advice names the service without changing anything") {
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kSvcBinaryMissing, b(true)},
                            {fact::kSvcBinary, t(L"C:\\Program Files\\Gone\\gone.exe")},
                            {fact::kSvcStartType, t(L"Automatic")},
                            {L"service.name", t(L"GoneSvc")}},
                           L"services.missing-binary", keep);
    CHECK(f && f->status == Status::Possible);
    if (!f) return;
    CHECK(f->explanation.find(L"gone.exe") != std::wstring::npos);
    CHECK(f->explanation.find(L"every start-up") != std::wstring::npos);
    CHECK(f->recommendation.find(L"sc delete GoneSvc") != std::wstring::npos);
    CHECK(status({{fact::kSvcBinary, t(L"C:\\x.exe")}}, L"services.missing-binary") == kNone);
}

TEST_CASE("service rules: the roll-up is ok only when nothing was flagged") {
    std::vector<Finding> keep = evaluateRules(reportOf({summary({{fact::kSvcTotal, i(210)}, {fact::kSvcUnreadable, i(0)}, {fact::kSvcEventCount, i(1)}})}));
    const Finding* ok = find(keep, L"services.overall");
    CHECK(ok && ok->status == Status::Ok);
    if (ok) CHECK(ok->title == L"No service problems found (210 services checked)");

    keep = evaluateRules(reportOf({summary({{fact::kSvcTotal, i(210)}, {fact::kSvcEventCount, i(0)}}),
                                   svcComponent({{fact::kSvcCoreDisabled, b(true)}})}));
    CHECK(!find(keep, L"services.overall"));
    CHECK(find(keep, L"services.core-disabled"));
}

TEST_CASE("service rules: unreadable sources are reported, not guessed") {
    std::vector<Finding> keep = evaluateRules(reportOf({summary({{fact::kSvcTotal, na(L"OpenSCManager: Access is denied.")},
                                                               {fact::kSvcEventCount, na(L"The System log could not be read.")}})}));
    int unavailable = 0;
    for (const Finding& f : keep)
        if (f.ruleId == L"services.overall") unavailable += f.status == Status::Unavailable ? 1 : 0;
    CHECK(unavailable == 2);
    CHECK(!find(keep, L"services.overall") || find(keep, L"services.overall")->status == Status::Unavailable);

    keep = evaluateRules(reportOf({summary({{fact::kSvcTotal, i(100)}, {fact::kSvcUnreadable, i(3)}, {L"services.unreadable_reason", t(L"Access is denied.")},
                                            {fact::kSvcEventCount, i(0)}})}));
    bool info = false;
    for (const Finding& f : keep)
        if (f.ruleId == L"services.overall" && f.status == Status::Info) info = f.title.starts_with(L"3 services' settings");
    CHECK(info);
}

TEST_CASE("service rules: every rule is in the catalogue under a documented id") {
    for (const RuleInfo& r : servicesRules()) {
        CHECK(std::wstring_view(r.id).starts_with(L"services."));
        CHECK(std::wstring_view(r.source).size() > 0);
    }
    CHECK(servicesRules().size() == 5);
}

TEST_CASE("service rules: one finding per service when its events are explained by another") {
    // Real PC: a leftover bank-security service (program missing, automatic) failed to start 3 times
    // and got two findings; a capture-card helper stopped with 1067 and crashed 3 times, also two.
    std::vector<Finding> keep;
    keep = evaluateRules(reportOf({svcComponent({{fact::kSvcBinaryMissing, b(true)}, {fact::kSvcBinary, t(L"C:\\Program Files\\Gone\\core.exe")},
                                                 {fact::kSvcStartType, t(L"Automatic")}, {fact::kSvcCrashEvents, i(0)},
                                                 {fact::kSvcStartFailures, i(3)}, {fact::kSvcEventDays, i(30)}})}));
    const Finding* missing = find(keep, L"services.missing-binary");
    CHECK(missing && missing->status == Status::Possible && !find(keep, L"services.crash-events"));
    if (missing) CHECK(missing->explanation.find(L"failed to start 3 times in the last 30 days") != std::wstring::npos);

    keep = evaluateRules(reportOf({svcComponent({{fact::kSvcAutoFailed, b(true)}, {fact::kSvcExitCode, i(1067)},
                                                 {fact::kSvcCrashEvents, i(3)}, {fact::kSvcStartFailures, i(0)}, {fact::kSvcEventDays, i(30)}})}));
    const Finding* stopped = find(keep, L"services.auto-stopped");
    CHECK(stopped && !find(keep, L"services.crash-events"));
    if (stopped) CHECK(stopped->explanation.find(L"crashed 3 times") != std::wstring::npos && stopped->evidence.size() >= 5);

    // Nothing else to explain them: the events keep their own finding.
    CHECK(status({{fact::kSvcCrashEvents, i(3)}, {fact::kSvcStartFailures, i(0)}}, L"services.crash-events") == Status::Possible);
}
