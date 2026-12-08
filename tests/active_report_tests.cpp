#include <string>

#include "core/active/active_report.h"
#include "core/active/workload.h"
#include "core/export/report_export.h"
#include "core/rules/rules.h"
#include "json_check.h"
#include "sample_report.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::active;

namespace {

const Property* prop(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

CpuLoadResult cpuResult() {
    CpuLoadResult r;
    r.end = TestEnd::Completed;
    r.plannedSeconds = r.elapsedSeconds = 60;
    r.threads = 8;
    r.unitsVerified = 1000;
    r.zoneLimitC = 90;
    for (int i = 0; i < 6; ++i) {
        LoadSample s;
        s.seconds = i;
        s.effectiveMHz = 4000.0;
        s.limitPct = 100.0;
        s.busyPct = 99.0;
        s.zoneC = Result<double>::fail(L"no ACPI thermal zone");
        r.samples.push_back(s);
    }
    return r;
}

}  // namespace

TEST_CASE("active report: components are labelled as active tests and carry their facts") {
    const Component c = cpuLoadComponent(cpuResult());
    CHECK(c.id == kCpuLoadId);
    CHECK(c.category == Category::Processor);
    CHECK(c.name.find(L"Active test: ") == 0);
    CHECK(isActiveTestComponent(c));
    CHECK(prop(c, L"active.cpu.computation_errors") && std::get<std::int64_t>(prop(c, L"active.cpu.computation_errors")->value) == 0);
    CHECK(prop(c, L"active.cpu.clock_drop_pct") && std::get<double>(prop(c, L"active.cpu.clock_drop_pct")->value) == 0.0);
    const Property* die = prop(c, L"active.cpu.die_temp");
    CHECK(die && std::holds_alternative<Unavailable>(die->value));
    const Property* zone = prop(c, L"active.cpu.max_zone_c");
    CHECK(zone && std::get<Unavailable>(zone->value).reason == L"no ACPI thermal zone");
    for (const Property& p : c.properties) CHECK(propertyLabel(p.key) != p.key);  // Every key has a label.
}

TEST_CASE("active report: memory and disk components, failed runs keep only what is known") {
    MemoryTestResult m;
    m.end = TestEnd::Failed;
    m.failure = L"not enough free memory";
    m.availableBytes = 900 * kMiB;
    const Component mc = memoryTestComponent(m);
    CHECK(!prop(mc, L"active.memory.mismatches"));
    CHECK(std::get<std::wstring>(prop(mc, L"active.end")->value) == L"could not run: not enough free memory");
    CHECK(memoryTestRun(m).outcome == RunOutcome::Failed);

    DiskTestResult d;
    d.end = TestEnd::Completed;
    d.fileBytes = 1024 * kMiB;
    d.busType = std::wstring(L"SATA");
    d.mediaType = std::wstring(L"SSD");
    d.seqMBps = 520.0;
    d.random = Result<LatencyStats>::fail(L"cancelled");
    d.fileDeleted = true;
    const Component dc = diskReadComponent(d);
    CHECK(std::get<std::wstring>(prop(dc, L"active.disk.class")->value) == L"SATA SSD");
    CHECK(std::get<std::int64_t>(prop(dc, L"active.disk.file_mb")->value) == 1024);
    CHECK(!prop(dc, L"active.disk.raw_seq_read_mbps"));
    for (const Property& p : dc.properties) CHECK(propertyLabel(p.key) != p.key);
    CHECK(diskReadRun(d).id == L"active.disk-read");
    CHECK(isActiveTestRun(diskReadRun(d)));
}

TEST_CASE("active report: merging replaces an earlier run of the same test") {
    Report r = test::makeSampleReport();
    const std::size_t components = r.components.size(), runs = r.runs.size();
    CpuLoadResult a = cpuResult();
    mergeIntoReport(r, cpuLoadComponent(a), cpuLoadRun(a));
    a.unitsVerified = 5;
    mergeIntoReport(r, cpuLoadComponent(a), cpuLoadRun(a));
    CHECK(r.components.size() == components + 1);
    CHECK(r.runs.size() == runs + 1);
    CHECK(std::get<std::int64_t>(prop(r.components.back(), L"active.cpu.units_verified")->value) == 5);
}

TEST_CASE("active report: JSON marks active-test components, findings and runs, and nothing else") {
    Report plain = test::makeSampleReport();
    const std::string before = exporting::toJson(plain);
    CHECK(before.find("activeTest") == std::string::npos);

    Report r = plain;
    const CpuLoadResult a = cpuResult();
    mergeIntoReport(r, cpuLoadComponent(a), cpuLoadRun(a));
    rules::applyRules(r);
    const std::string j = exporting::toJson(r);
    CHECK(test::JsonChecker::valid(j));
    std::size_t marks = 0;
    for (std::size_t at = j.find("\"activeTest\": true"); at != std::string::npos; at = j.find("\"activeTest\": true", at + 1)) ++marks;
    std::size_t activeFindings = 0;
    for (const Finding& f : r.findings) activeFindings += isActiveTestFinding(f) ? 1 : 0;
    CHECK(activeFindings >= 2);
    CHECK(marks == 1 + 1 + activeFindings);  // component + run + findings
    CHECK(j.find("\"schemaVersion\": 1") != std::string::npos);
}

TEST_CASE("active report: CPU seconds are clamped to the hard limits") {
    CHECK(clampCpuSeconds(1) == kCpuMinSeconds);
    CHECK(clampCpuSeconds(10'000) == kCpuMaxSeconds);
    CHECK(clampCpuSeconds(0) == kCpuDefaultSeconds);
    CHECK(clampCpuSeconds(120) == 120);
}
