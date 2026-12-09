#include <algorithm>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

#include "core/compare/report_reader.h"
#include "core/guide/recommendations.h"
#include "core/rules/rules.h"
#include "rule_ids.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::guide;

namespace {

Report realReport() {
    std::ifstream in(std::string(PCHC_SOURCE_DIR) + "/tests/fixtures/real-pc-2026-12-08-second.json", std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    auto r = compare::readReportJson(ss.str());
    CHECK(r.ok());
    return r ? *r : Report{};
}

Finding make(const wchar_t* rule, Status s, const wchar_t* subject, const wchar_t* title) {
    Finding f;
    f.ruleId = rule;
    f.status = s;
    f.subject = subject;
    f.title = title;
    return f;
}

std::vector<std::wstring> ids(const std::vector<Tip>& tips) {
    std::vector<std::wstring> out;
    for (const Tip& t : tips) out.push_back(t.id);
    return out;
}

// Rule ids that findings can carry: the rules catalog plus the ids that collectors' own reports emit.
std::set<std::wstring> knownRules() {
    std::set<std::wstring> out;
    for (const test::ExtraRuleId& r : test::extraRuleIds()) out.insert(std::wstring(r.id));
    for (const rules::RuleInfo& r : rules::ruleCatalog()) out.insert(r.id);
    return out;
}

}  // namespace

TEST_CASE("recommendations: every rule has a tip or a stated reason for none") {
    std::set<std::wstring> triggered, tipIds;
    for (const TipRule& r : tipRules()) {
        CHECK(tipIds.insert(std::wstring(r.id)).second);  // Unique ids.
        CHECK(!r.title.empty() && !r.lead.empty() && !r.steps.empty() && !r.benefit.empty() && !r.triggers.empty());
        // Benefits are qualitative: no invented figures.
        CHECK(std::none_of(r.benefit.begin(), r.benefit.end(), [](wchar_t c) { return c >= L'0' && c <= L'9'; }));
        for (const Trigger& t : r.triggers) {
            CHECK(t.statuses != 0);
            if (t.ruleId != kNeedsAdminRule) triggered.insert(std::wstring(t.ruleId));
        }
    }
    const auto known = knownRules();
    for (const std::wstring& id : triggered) {
        if (!known.count(id)) std::wcerr << L"trigger names an unknown rule: " << id << L"\n";
        CHECK(known.count(id) == 1);
    }
    std::set<std::wstring> skipped;
    for (const NoTip& n : rulesWithoutTip()) {
        if (!known.count(std::wstring(n.ruleId))) std::wcerr << L"no-tip names an unknown rule: " << n.ruleId << L"\n";
        CHECK(known.count(std::wstring(n.ruleId)) == 1);
        CHECK(!n.reason.empty());
        CHECK(triggered.count(std::wstring(n.ruleId)) == 0);
        skipped.insert(std::wstring(n.ruleId));
    }
    for (const std::wstring& id : known) {
        const bool covered = triggered.count(id) || skipped.count(id);
        if (!covered) std::wcerr << L"rule without a tip or a reason: " << id << L"\n";
        CHECK(covered);
    }
}

TEST_CASE("recommendations: a tip needs its triggering evidence") {
    CHECK(recommendations(Report{}).empty());

    Report r;
    r.findings.push_back(make(L"memory.xmp-speed", Status::Ok, L"Memory speed", L"Memory runs at its rated speed"));
    r.findings.push_back(make(L"os.pending-reboot", Status::Info, L"Pending restart", L"No restart pending"));
    CHECK(recommendations(r).empty());  // Good results and notes of problem-only triggers pick nothing.

    r.findings.push_back(make(L"memory.xmp-speed", Status::Possible, L"Memory speed", L"Memory runs at 2400 MT/s; its part number is a 2933 MT/s kit"));
    auto tips = recommendations(r);
    CHECK((ids(tips) == std::vector<std::wstring>{L"enable-memory-profile"}));
    CHECK(tips[0].findings == std::vector<std::size_t>{2});
    CHECK(tips[0].worst == Status::Possible);
    CHECK(tips[0].difficulty == Difficulty::Advanced);
    CHECK((tips[0].evidence == std::vector<std::wstring>{L"Memory speed: Memory runs at 2400 MT/s; its part number is a 2933 MT/s kit"}));
    CHECK(tipWhy(tips[0]).find(L"2933 MT/s") != std::wstring::npos);
}

TEST_CASE("recommendations: notes trigger only the tips that ask for them") {
    Report r;
    r.findings.push_back(make(L"config.bios-age", Status::Info, L"Firmware (BIOS / UEFI)", L"The firmware (BIOS/UEFI) is 8.4 years old"));
    r.findings.push_back(make(L"system.machine", Status::Info, L"Computer", L"Gigabyte Z370 AORUS Gaming 7 (Desktop)"));
    auto tips = recommendations(r);
    CHECK((ids(tips) == std::vector<std::wstring>{L"bios-update"}));
    CHECK(tips[0].findings == std::vector<std::size_t>{0});  // The board is quoted, not a trigger.
    CHECK((tips[0].evidence == std::vector<std::wstring>{L"Firmware (BIOS / UEFI): The firmware (BIOS/UEFI) is 8.4 years old",
                                                         L"Computer: Gigabyte Z370 AORUS Gaming 7 (Desktop)"}));
}

TEST_CASE("recommendations: the administrator tip only for a standard-user report") {
    Report r;
    Finding f = make(L"storage.health-data", Status::Unavailable, L"Disk 2", L"Drive health (SMART): could not be verified");
    f.explanation = L"Reason: Reading drive health needs administrator rights.";
    r.findings.push_back(f);
    r.findings.push_back(make(L"cpu.temperature", Status::Unavailable, L"CPU", L"Processor temperature could not be read"));
    r.elevated = false;
    auto tips = recommendations(r);
    CHECK((ids(tips) == std::vector<std::wstring>{L"run-as-administrator"}));
    CHECK(tips[0].findings == std::vector<std::size_t>{0});
    r.elevated = true;
    CHECK(recommendations(r).empty());
}

TEST_CASE("recommendations: problems first, then possible problems, then notes") {
    Report r;
    r.findings.push_back(make(L"config.bios-age", Status::Info, L"Firmware", L"8 years old"));
    r.findings.push_back(make(L"os.pending-reboot", Status::Possible, L"Pending restart", L"Windows is waiting for a restart"));
    r.findings.push_back(make(L"stability.unexpected-shutdowns", Status::Confirmed, L"Event log", L"3 unexpected shutdown(s)"));
    r.findings.push_back(make(L"memory.commit-peak", Status::Possible, L"Commit", L"peak 113.2 %"));
    CHECK((ids(recommendations(r)) ==
           std::vector<std::wstring>{L"unexpected-shutdowns", L"memory-commit", L"pending-restart", L"bios-update"}));
}

TEST_CASE("recommendations: why lists at most five findings") {
    Tip t;
    t.lead = L"Lead.";
    for (int i = 0; i < 7; ++i) t.evidence.push_back(L"e" + std::to_wstring(i));
    const std::wstring why = tipWhy(t);
    CHECK(why.find(L"e4") != std::wstring::npos);
    CHECK(why.find(L"e5") == std::wstring::npos);
    CHECK(why.find(L"and 2 more") != std::wstring::npos);
    t.steps = {L"One", L"Two"};
    t.benefit = L"Gain.";
    const std::wstring d = describeTip(t);
    CHECK(d.find(L"1. One\r\n2. Two") != std::wstring::npos);
    CHECK(d.find(L"does not change anything") != std::wstring::npos);
}

TEST_CASE("recommendations: the real PC's tips") {
    const Report r = realReport();
    const auto tips = recommendations(r);
    CHECK((ids(tips) == std::vector<std::wstring>{L"unexpected-shutdowns", L"enable-memory-profile", L"memory-commit",
                                                  L"pending-restart", L"services-left-behind", L"device-drivers",
                                                  L"unsigned-drivers", L"run-as-administrator", L"bios-update"}));
    const auto& services = *std::find_if(tips.begin(), tips.end(), [](const Tip& t) { return t.id == L"services-left-behind"; });
    CHECK(services.findings.size() == 3);  // Warsaw, Ripsaw, VSSrv; Steam's two failures are only a note.
    const auto& bios = *std::find_if(tips.begin(), tips.end(), [](const Tip& t) { return t.id == L"bios-update"; });
    CHECK(tipWhy(bios).find(L"Z370 AORUS Gaming 7") != std::wstring::npos);
    CHECK(tipWhy(bios).find(L"8.4 years") != std::wstring::npos);
    // D: has 10.4 % free, above the free-space rule's limit: no free-space tip.
    CHECK(std::none_of(tips.begin(), tips.end(), [](const Tip& t) { return t.id == L"free-space"; }));
}

TEST_CASE("recommendations: the What you can do page") {
    const Report real = realReport();
    const Sheet s = tipsSheet(real, recommendations(real));
    CHECK(s.sections.size() == 2);
    CHECK(s.sections[0].rows[0].what == L"Suggestions only");
    CHECK(s.sections[1].rows.size() == 9);
    CHECK(s.sections[1].rows[0].what == L"Find out why the PC switches off by itself");
    CHECK(s.sections[1].rows[0].icon == Status::Confirmed);
    CHECK(s.sections[1].rows[0].target == dashboard::Target::Stability);
    CHECK(s.sections[1].rows[0].details.find(L"Kernel-Power 41") != std::wstring::npos);
    const Sheet empty = tipsSheet(Report{}, {});
    CHECK(empty.sections[1].rows[0].what == L"Not checked yet");
}
