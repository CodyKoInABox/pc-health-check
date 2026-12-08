#include "core/rules/hardware.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

std::vector<Finding> evaluate(Category cat, std::initializer_list<Kv> facts) {
    std::vector<Finding> out;
    evaluateHardware(reportOf({component(cat, L"Test device", facts)}), out);
    return out;
}

Status statusOf(Category cat, std::initializer_list<Kv> facts, const wchar_t* ruleId) {
    const auto out = evaluate(cat, facts);
    const Finding* f = find(out, ruleId);
    return f ? f->status : Status::Unavailable;
}

}  // namespace

TEST_CASE("memory: commit charge threshold at 90 %") {
    CHECK(statusOf(Category::Memory, {{fact::kMemCommitPct, d(89.9)}}, L"memory.commit") == Status::Ok);
    CHECK(statusOf(Category::Memory, {{fact::kMemCommitPct, d(90)}}, L"memory.commit") == Status::Possible);
}

TEST_CASE("memory: configured speed below rated is a possible misconfiguration, equal is ok") {
    const auto low = evaluate(Category::Memory, {{fact::kMemRatedMhz, i(3600)}, {fact::kMemConfiguredMhz, i(2133)}});
    CHECK(low[0].status == Status::Possible);
    CHECK(low[0].tags.has(Tag::Misconfiguration));
    CHECK(low[0].tags.has(Tag::Bottleneck));
    CHECK(low[0].title.find(L"2133") != std::wstring::npos);
    CHECK(low[0].evidence.size() == 2);
    CHECK(evaluate(Category::Memory, {{fact::kMemRatedMhz, i(3200)}, {fact::kMemConfiguredMhz, i(3200)}})[0].status == Status::Ok);
}

TEST_CASE("memory: speed needs both values; one unavailable value is reported as such") {
    CHECK(evaluate(Category::Memory, {{fact::kMemRatedMhz, i(3200)}}).empty());
    const auto out = evaluate(Category::Memory, {{fact::kMemRatedMhz, i(3200)}, {fact::kMemConfiguredMhz, na(L"SMBIOS not readable")}});
    CHECK(out.size() == 1);
    CHECK(out[0].status == Status::Unavailable);
}

TEST_CASE("memory: diagnostic errors are confirmed") {
    CHECK(statusOf(Category::Memory, {{fact::kMemDiagnosticErrors, i(0)}}, L"memory.diagnostic-errors") == Status::Ok);
    CHECK(statusOf(Category::Memory, {{fact::kMemDiagnosticErrors, i(4)}}, L"memory.diagnostic-errors") == Status::Confirmed);
}

TEST_CASE("cpu: throttling observed is possible") {
    CHECK(statusOf(Category::Processor, {{fact::kCpuThermalThrottling, b(true)}}, L"cpu.thermal-throttling") == Status::Possible);
    CHECK(statusOf(Category::Processor, {{fact::kCpuThermalThrottling, b(false)}}, L"cpu.thermal-throttling") == Status::Ok);
}

TEST_CASE("gpu: reduced PCIe width is possible and the text warns about idle power saving") {
    const auto out = evaluate(Category::Graphics, {{fact::kGpuPcieWidth, i(8)}, {fact::kGpuPcieMaxWidth, i(16)}});
    CHECK(out[0].status == Status::Possible);
    CHECK(out[0].explanation.find(L"idle") != std::wstring::npos);
    CHECK(evaluate(Category::Graphics, {{fact::kGpuPcieWidth, i(16)}, {fact::kGpuPcieMaxWidth, i(16)}})[0].status == Status::Ok);
}

TEST_CASE("battery: wear is derived from design and full-charge capacity only") {
    const auto at = [](double full) {
        return evaluate(Category::Battery, {{fact::kBatteryDesignMwh, d(50000)}, {fact::kBatteryFullMwh, d(full)}});
    };
    CHECK(at(50000)[0].status == Status::Ok);
    CHECK(at(52000)[0].status == Status::Ok);      // Above design: zero wear, never negative.
    CHECK(at(41000)[0].status == Status::Ok);      // 18 % worn.
    CHECK(at(40000)[0].status == Status::Info);    // 20 % worn.
    CHECK(at(30000)[0].status == Status::Possible);  // 40 % worn.
    CHECK(at(20000)[0].status == Status::Confirmed);  // 60 % worn.
    CHECK(at(30000)[0].title.find(L"60 %") != std::wstring::npos);
    CHECK(at(30000)[0].tags.has(Tag::Wear));
}

TEST_CASE("battery: a zero design capacity gives no verdict instead of dividing by zero") {
    CHECK(evaluate(Category::Battery, {{fact::kBatteryDesignMwh, d(0)}, {fact::kBatteryFullMwh, d(100)}}).empty());
}

TEST_CASE("hardware: rules only look at their own category") {
    CHECK(evaluate(Category::Storage, {{fact::kMemCommitPct, d(99)}}).empty());
}

TEST_CASE("hardware: every emitted rule id is in the rule table") {
    std::vector<Finding> out;
    evaluateHardware(reportOf({component(Category::Memory, L"M",
                                         {{fact::kMemCommitPct, d(95)}, {fact::kMemRatedMhz, i(3600)}, {fact::kMemConfiguredMhz, i(2133)}, {fact::kMemDiagnosticErrors, i(1)}}),
                               component(Category::Processor, L"C", {{fact::kCpuThermalThrottling, b(true)}}),
                               component(Category::Graphics, L"G", {{fact::kGpuPcieWidth, i(4)}, {fact::kGpuPcieMaxWidth, i(16)}}),
                               component(Category::Battery, L"B", {{fact::kBatteryDesignMwh, d(100)}, {fact::kBatteryFullMwh, d(10)}})}),
                     out);
    CHECK(out.size() == hardwareRules().size());
    for (const Finding& f : out) {
        bool known = false;
        for (const RuleInfo& r : hardwareRules()) known = known || f.ruleId == r.id;
        CHECK(known);
    }
}
