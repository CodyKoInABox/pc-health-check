#include <algorithm>
#include <fstream>
#include <sstream>

#include "core/compare/report_reader.h"
#include "core/guide/health_summary.h"
#include "core/guide/plain_text.h"
#include "core/guide/sheet.h"
#include "core/rules/rules.h"
#include "rule_ids.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::guide;

namespace {

Report loadFixture(const char* name) {
    std::ifstream in(std::string(PCHC_SOURCE_DIR) + "/tests/fixtures/" + name, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    auto r = compare::readReportJson(ss.str());
    CHECK(r.ok());
    return r ? *r : Report{};
}

// The user's second real report (Windows 10 22H2, i9-9900K, standard user), sanitized.
Report secondReport() { return loadFixture("real-pc-2026-12-08-second.json"); }

Finding finding(const wchar_t* rule, Status s, const wchar_t* subject, Category c = Category::System) {
    Finding f;
    f.ruleId = rule;
    f.status = s;
    f.subject = subject;
    f.title = std::wstring(subject) + L" title";
    f.category = c;
    return f;
}

}  // namespace

TEST_CASE("guide: every rule in the catalogue has everyday wording") {
    for (const rules::RuleInfo& r : rules::ruleCatalog()) {
        const auto t = plainTextFor(r.id);
        CHECK(t.has_value());
        if (t) CHECK(!t->headline.empty() && !t->why.empty());
    }
    for (const test::ExtraRuleId& r : test::extraRuleIds())
        if (!r.description) CHECK(plainTextFor(r.id).has_value());  // Collector reports' own findings too.
    CHECK(!plainTextFor(L"no.such-rule"));
}

TEST_CASE("guide: the verdict is a fixed mapping from counts, never a score") {
    CHECK(verdictFor({}) == Verdict::NotChecked);
    CHECK(verdictFor({.couldntCheck = 3}) == Verdict::CouldNotTell);
    CHECK(verdictFor({.couldntCheck = 3, .good = 1}) == Verdict::LooksHealthy);
    CHECK(verdictFor({.worthChecking = 1, .couldntCheck = 3, .good = 50}) == Verdict::WorthALook);
    CHECK(verdictFor({.problems = 1, .good = 50}) == Verdict::NeedsAttention);
    CHECK(verdictFor({.problems = 1, .worthChecking = 9}) == Verdict::NeedsAttention);
    CHECK(verdictStatus(Verdict::NeedsAttention) == Status::Confirmed);
    CHECK(verdictStatus(Verdict::WorthALook) == Status::Possible);
    CHECK(verdictStatus(Verdict::LooksHealthy) == Status::Ok);
    CHECK(verdictStatus(Verdict::CouldNotTell) == Status::Unavailable);
    CHECK(verdictSentence(Verdict::NeedsAttention, {1, 7, 6, 41}) ==
          L"Needs attention: 1 problem and 7 things worth checking. 6 things couldn't be checked.");
    CHECK(verdictSentence(Verdict::NeedsAttention, {2, 0, 0, 1}) == L"Needs attention: 2 problems.");
    CHECK(verdictSentence(Verdict::WorthALook, {0, 1, 1, 3}) ==
          L"Worth a look: no problems found, but 1 thing is worth checking. 1 thing couldn't be checked.");
    CHECK(verdictSentence(Verdict::LooksHealthy, {0, 0, 0, 3}) == L"Looks healthy: no problems found.");
    CHECK(verdictSentence(Verdict::NotChecked, {}).starts_with(L"Not checked yet: "));
}

TEST_CASE("guide: issues group the same rule, problems first, data risks before settings") {
    Report r;
    r.findings = {finding(L"devices.driver-unsigned", Status::Possible, L"FakerInput Device", Category::Configuration),
                  finding(L"config.bios-age", Status::Info, L"Firmware"),
                  finding(L"devices.driver-unsigned", Status::Possible, L"Oculus Bus", Category::Configuration),
                  finding(L"memory.xmp-speed", Status::Possible, L"Memory speed", Category::Memory),
                  finding(L"stability.unexpected-shutdowns", Status::Confirmed, L"Event log", Category::Stability),
                  finding(L"storage.health-data", Status::Unavailable, L"Disk 2", Category::Storage),
                  finding(L"memory.commit", Status::Ok, L"Memory", Category::Memory)};
    r.findings[5].explanation = L"This check could not run. Reason: Requires administrator rights (Tools > Restart as Administrator).";
    const HealthSummary h = buildHealthSummary(r);
    CHECK(h.issues.size() == 3);
    CHECK(h.issues[0].ruleId == L"stability.unexpected-shutdowns" && h.issues[0].status == Status::Confirmed);
    CHECK(h.issues[0].headline == L"The PC switched off without shutting down properly");
    CHECK(h.issues[1].ruleId == L"memory.xmp-speed");  // Memory before Configuration
    CHECK((h.issues[2].subjects == std::vector<std::wstring>{L"FakerInput Device", L"Oculus Bus"}));
    CHECK((h.issues[2].findings == std::vector<std::size_t>{0, 2}));
    CHECK(h.issues[2].target == dashboard::Target::Devices);
    CHECK(h.counts.problems == 1 && h.counts.worthChecking == 2 && h.counts.couldntCheck == 1 && h.counts.good == 1);
    CHECK(h.unchecked.size() == 1 && h.unchecked[0].needsAdmin);
    CHECK(h.unchecked[0].reason == L"Requires administrator rights (Tools > Restart as Administrator).");
    CHECK(h.unchecked[0].how.starts_with(L"Run as administrator"));
    r.elevated = true;
    CHECK(buildHealthSummary(r).unchecked[0].how.starts_with(L"Even with administrator rights"));
}

TEST_CASE("guide: top issues are capped and the rest counted") {
    Report r;
    for (int i = 0; i < 13; ++i) {
        Finding f = finding(L"x", Status::Possible, L"s");
        f.ruleId = L"rule." + std::to_wstring(i);
        r.findings.push_back(f);
    }
    const HealthSummary h = buildHealthSummary(r);
    CHECK(h.issues.size() == kMaxTopIssues && h.moreIssues == 3 && h.counts.worthChecking == 13);
    CHECK(h.issues[0].headline == L"s title");  // No wording: the finding's own title.
}

TEST_CASE("guide: an empty report says not checked; the context says how results were obtained") {
    const HealthSummary empty = buildHealthSummary(Report{});
    CHECK(empty.verdict == Verdict::NotChecked && empty.issues.empty() && empty.healthy.empty());
    Report r;
    r.startedUnixMs = 1796773206806;
    CHECK(buildHealthSummary(r).context == L"Checked 2026-12-08 23:40:06 UTC as a standard user (some checks need administrator) \u00B7 live results");
    r.elevated = true;
    CHECK(buildHealthSummary(r, RunContext{true, L"pc.json", true}).context ==
          L"Checked 2026-12-08 23:40:06 UTC as administrator \u00B7 saved report pc.json");
    CHECK(buildHealthSummary(r, RunContext{false, L"", false}).context == L"Checked 2026-12-08 23:40:06 UTC as administrator");
}

TEST_CASE("guide: the real PC's summary reads right") {
    const Report r = secondReport();
    const HealthSummary h = buildHealthSummary(r);
    CHECK(h.verdict == Verdict::NeedsAttention);
    CHECK(h.sentence == L"Needs attention: 1 problem and 8 things worth checking. 6 things couldn't be checked.");
    CHECK(h.issues.size() == 9 && h.moreIssues == 0);
    CHECK(h.issues[0].ruleId == L"stability.unexpected-shutdowns");
    bool unsignedGrouped = false, xmp = false;
    for (const Issue& is : h.issues) {
        if (is.ruleId == L"devices.driver-unsigned") unsignedGrouped = is.subjects.size() == 2;
        if (is.ruleId == L"memory.xmp-speed") xmp = is.target == dashboard::Target::Memory;
    }
    CHECK(unsignedGrouped);
    CHECK(xmp);
    std::vector<std::wstring> healthy;
    for (const HealthyPart& p : h.healthy) healthy.push_back(p.item);
    CHECK(std::find(healthy.begin(), healthy.end(), std::wstring(L"Processor")) != healthy.end());
    CHECK(std::find(healthy.begin(), healthy.end(), std::wstring(L"Graphics")) != healthy.end());
    CHECK(std::find(healthy.begin(), healthy.end(), std::wstring(L"Memory")) == healthy.end());     // 2 possible problems
    CHECK(std::find(healthy.begin(), healthy.end(), std::wstring(L"Stability")) == healthy.end());  // a problem
    // A part that is good but partly unverified says so (the USB drive's health data needs administrator).
    const auto disk2 = std::find_if(h.healthy.begin(), h.healthy.end(), [](const HealthyPart& p) { return p.item == L"Disk 2"; });
    CHECK(disk2 != h.healthy.end());
    if (disk2 != h.healthy.end()) CHECK(disk2->value.ends_with(L" \u00B7 1 not verified"));
    CHECK(h.unchecked.size() == 6);
    CHECK(h.unchecked[0].what == L"Disk 2: Drive health (SMART): could not be verified" && h.unchecked[0].needsAdmin);
    bool secureBoot = false;
    for (const Unchecked& u : h.unchecked)
        if (u.what.find(L"Secure Boot") != std::wstring::npos)
            secureBoot = u.how == L"Nothing to do: this PC starts in legacy BIOS mode, which has no Secure Boot.";
    CHECK(secureBoot);
    CHECK(describeIssue(r, h.issues[0]).find(L"3 unexpected shutdown(s) in the last 30 days") != std::wstring::npos);
}

TEST_CASE("guide: status words and the legend") {
    CHECK(statusWord(Status::Confirmed) == L"Problem");
    CHECK(statusWord(Status::Unavailable) == L"Couldn't check");
    const std::wstring legend = statusLegend();
    CHECK(legend.find(L"Possible problem: ") != std::wstring::npos && legend.find(L"Note: ") != std::wstring::npos);
}

TEST_CASE("guide: the Health summary sheet for the real PC") {
    const Report r = secondReport();
    const Sheet s = healthSheet(r, buildHealthSummary(r, RunContext{true, L"report.json", true}));
    CHECK(s.sections.size() == 5);
    CHECK(s.sections[0].rows[0].what == L"Needs attention" && s.sections[0].rows[0].icon == Status::Confirmed);
    CHECK(s.sections[0].rows[1].text.ends_with(L"saved report report.json"));
    // The details pane opens with the full verdict and run context, which the list columns cut off.
    CHECK(s.hint.starts_with(L"Needs attention: 1 problem and 8 things worth checking. 6 things couldn't be checked.\r\n"));
    CHECK(s.hint.find(L"saved report report.json") != std::wstring::npos);
    CHECK(s.sections[1].title == L"Top issues");
    const SheetRow& first = s.sections[1].rows[0];
    CHECK(first.what == L"The PC switched off without shutting down properly" && first.status == L"Problem");
    CHECK(first.text.starts_with(L"Event log \u2014 Sudden power-offs"));
    CHECK(first.target == dashboard::Target::Stability);
    CHECK(s.sections[3].title == L"Couldn't check" && s.sections[3].rows[0].text.starts_with(L"Run as administrator"));
    CHECK(s.sections[4].rows.size() == 5 && s.sections[4].rows[0].what == L"Problem");
}

TEST_CASE("guide: sheets before a check and short lists") {
    const Sheet s = healthSheet(Report{}, buildHealthSummary(Report{}));
    CHECK(s.sections.size() == 1 && s.sections[0].rows.size() == 1 && s.sections[0].rows[0].what == L"Not checked yet");
    CHECK(shortList({L"A", L"B"}) == L"A, B");
    CHECK(shortList({L"A", L"B", L"C", L"D"}) == L"A, B and 2 more");
    CHECK(shortList({}) == L"");
}
