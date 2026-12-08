#include <set>

#include "core/rules/coverage.h"
#include "core/rules/rules.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

CollectorRun run(const wchar_t* id, const wchar_t* name, RunOutcome outcome, const wchar_t* message = L"") {
    CollectorRun r;
    r.id = id;
    r.name = name;
    r.outcome = outcome;
    r.message = message;
    return r;
}

// A deliberately unhealthy machine, all from synthetic facts.
Report sickPc() {
    Report r = reportOf({
        component(Category::Storage, L"Disk 0: Test HDD",
                  {{fact::kDiskMediaType, t(L"HDD")}, {fact::kSmartOverallPassed, b(true)}, {fact::kAtaReallocatedSectors, i(24)},
                   {fact::kDiskTemperatureC, d(41)}}),
        component(Category::Storage, L"C:", {{fact::kVolumeFreePct, d(4)}, {fact::kVolumeFreeBytes, d(20.0 * 1024 * 1024 * 1024)}}),
        component(Category::Memory, L"Memory", {{fact::kMemRatedMhz, i(3600)}, {fact::kMemConfiguredMhz, i(2133)}}),
        component(Category::Stability, L"Event log", {{fact::kEventsDiskErrors, i(6)}, {fact::kEventsBugchecks, i(3)}}),
        component(Category::Battery, L"Battery", {{fact::kBatteryDesignMwh, d(50000)}, {fact::kBatteryFullMwh, d(29000)}}),
    });
    r.runs = {run(L"storage.smart", L"Disk health", RunOutcome::Completed),
              run(L"security.defender", L"Security status", RunOutcome::Skipped, L"Needs administrator rights.")};
    return r;
}

}  // namespace

TEST_CASE("engine: an empty report yields no findings, nothing is invented") {
    CHECK(evaluateRules(Report{}).empty());
}

TEST_CASE("engine: the sick PC gets the expected verdicts from all families") {
    const std::vector<Finding> out = evaluateRules(sickPc());
    CHECK(find(out, L"storage.ata.reallocated-sectors")->status == Status::Possible);
    CHECK(find(out, L"storage.smart.overall")->status == Status::Ok);
    CHECK(find(out, L"storage.temperature")->status == Status::Ok);
    CHECK(find(out, L"storage.volume.free-space")->status == Status::Possible);
    CHECK(find(out, L"memory.speed-below-rated")->status == Status::Possible);
    CHECK(find(out, L"stability.bugchecks")->status == Status::Confirmed);
    CHECK(find(out, L"stability.disk-errors")->status == Status::Possible);
    CHECK(find(out, L"stability.correlation.disk-errors-and-drive-damage")->status == Status::Confirmed);
    CHECK(find(out, L"battery.wear")->status == Status::Possible);
    CHECK(find(out, L"coverage.collector")->status == Status::Unavailable);
    CHECK(find(out, L"coverage.collector")->category == Category::Security);
}

TEST_CASE("engine: evaluateRules is pure and deterministic") {
    const Report r = sickPc();
    const std::vector<Finding> a = evaluateRules(r);
    const std::vector<Finding> b = evaluateRules(r);
    CHECK(r.findings.empty());
    CHECK(a.size() == b.size());
    for (std::size_t k = 0; k < a.size() && k < b.size(); ++k) {
        CHECK(a[k].ruleId == b[k].ruleId);
        CHECK(a[k].title == b[k].title);
    }
}

TEST_CASE("engine: applyRules appends once, keeps collector findings and is idempotent") {
    Report r = sickPc();
    Finding own;
    own.ruleId = L"vendor.custom";
    own.status = Status::Info;
    r.findings.push_back(own);
    applyRules(r);
    const std::size_t once = r.findings.size();
    CHECK(once > 1);
    CHECK(find(r.findings, L"vendor.custom") != nullptr);
    applyRules(r);
    CHECK(r.findings.size() == once);
}

TEST_CASE("engine: a collector's own wear finding also feeds the correlation") {
    Report r = reportOf({component(Category::Stability, L"Event log", {{fact::kEventsDiskErrors, i(2)}})});
    Finding own;
    own.ruleId = L"vendor.smart";
    own.category = Category::Storage;
    own.status = Status::Possible;
    own.tags = TagSet{Tag::Wear};
    own.subject = L"Disk 9";
    own.title = L"Vendor says worn";
    r.findings.push_back(own);
    CHECK(find(evaluateRules(r), L"stability.correlation.disk-errors-and-drive-damage") != nullptr);
}

TEST_CASE("coverage: unfinished runs become could-not-verify findings in their category") {
    Report r;
    r.runs = {run(L"storage.smart", L"Disk health", RunOutcome::Completed),
              run(L"storage.nvme", L"NVMe health", RunOutcome::Skipped, L"Needs administrator rights."),
              run(L"events.system", L"Event log", RunOutcome::Failed, L"Internal error: x"),
              run(L"gpu.nvml", L"GPU sensors", RunOutcome::Partial, L"NVML not installed"),
              run(L"cpu.info", L"Processor", RunOutcome::Cancelled, L"Cancelled")};
    std::vector<Finding> out;
    evaluateCoverage(r, out);
    CHECK(out.size() == 4);
    for (const Finding& f : out) CHECK(f.status == Status::Unavailable);
    CHECK(out[0].category == Category::Storage);
    CHECK(out[0].title == L"NVMe health was skipped");
    CHECK(out[0].explanation.find(L"Needs administrator rights.") != std::wstring::npos);
    CHECK(out[1].category == Category::Stability);
    CHECK(out[2].category == Category::Graphics);
    CHECK(out[3].category == Category::Processor);
}

TEST_CASE("coverage: opt-in active tests that were not selected are not 'unverified'") {
    Report r;
    r.runs = {run(L"active.disk-read", L"Disk read test", RunOutcome::Skipped, L"Active test not selected (opt-in only).")};
    std::vector<Finding> out;
    evaluateCoverage(r, out);
    CHECK(out.empty());
}

TEST_CASE("coverage: collector ids map to categories, unknown ones to System") {
    CHECK(categoryForCollectorId(L"storage.smart") == Category::Storage);
    CHECK(categoryForCollectorId(L"os.integrity") == Category::OsIntegrity);
    CHECK(categoryForCollectorId(L"mystery.thing") == Category::System);
}

TEST_CASE("catalog: ids are unique, documented and well-formed") {
    const std::vector<RuleInfo> catalog = ruleCatalog();
    CHECK(catalog.size() > 30);
    std::set<std::wstring> seen;
    for (const RuleInfo& r : catalog) {
        CHECK(seen.insert(r.id).second);
        CHECK(std::wstring(r.id).find(L'.') != std::wstring::npos);
        CHECK(std::wstring(r.id).find(L' ') == std::wstring::npos);
        CHECK(*r.title != 0 && *r.inputs != 0 && *r.thresholds != 0 && *r.source != 0);
    }
}
