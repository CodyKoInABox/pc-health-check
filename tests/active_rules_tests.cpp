#include "core/active/active_report.h"
#include "core/rules/active.h"
#include "core/rules/rules.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

Component cpu(std::initializer_list<Kv> facts) {
    Component c = component(Category::Processor, L"cpu", facts);
    c.id = active::kCpuLoadId;
    return c;
}

std::vector<Finding> eval(Component c) {
    std::vector<Finding> out;
    evaluateActiveTests(reportOf({std::move(c)}), out);
    return out;
}

Status statusOf(const std::vector<Finding>& v, const wchar_t* id) {
    const Finding* f = find(v, id);
    return f ? f->status : static_cast<Status>(255);
}

}  // namespace

TEST_CASE("active rules: computation errors are confirmed, none is OK") {
    const auto bad = eval(cpu({{fact::kActiveCpuErrors, i(2)}, {fact::kActiveCpuUnits, i(900)}, {L"active.cpu.first_error", t(L"unit 3: ...")}}));
    CHECK(statusOf(bad, L"active.cpu.computation") == Status::Confirmed);
    CHECK(find(bad, L"active.cpu.computation")->evidence.size() == 3);
    const auto good = eval(cpu({{fact::kActiveCpuErrors, i(0)}, {fact::kActiveCpuUnits, i(900)}}));
    CHECK(statusOf(good, L"active.cpu.computation") == Status::Ok);
    const auto none = eval(cpu({{fact::kActiveCpuErrors, i(0)}, {fact::kActiveCpuUnits, i(0)}}));
    CHECK(statusOf(none, L"active.cpu.computation") == Status::Unavailable);
}

TEST_CASE("active rules: clock drop while limited is possible, otherwise info or OK") {
    const auto slow = eval(cpu({{fact::kActiveCpuLimitedSharePct, d(80)}, {fact::kActiveCpuClockDropPct, d(25)}}));
    CHECK(statusOf(slow, L"active.cpu.clock") == Status::Possible);
    CHECK(find(slow, L"active.cpu.clock")->tags.has(Tag::Bottleneck));
    const auto limitedOnly = eval(cpu({{fact::kActiveCpuLimitedSharePct, d(80)}, {fact::kActiveCpuClockDropPct, d(3)}}));
    CHECK(statusOf(limitedOnly, L"active.cpu.clock") == Status::Info);
    const auto dropOnly = eval(cpu({{fact::kActiveCpuLimitedSharePct, d(10)}, {fact::kActiveCpuClockDropPct, d(30)}}));
    CHECK(statusOf(dropOnly, L"active.cpu.clock") == Status::Ok);
    const auto noCounter = eval(cpu({{fact::kActiveCpuLimitedSharePct, na(L"counter missing")}, {fact::kActiveCpuClockDropPct, na(L"counter missing")}}));
    CHECK(statusOf(noCounter, L"active.cpu.clock") == Status::Unavailable);
}

TEST_CASE("active rules: temperature guard and unreadable sensors") {
    const auto hot = eval(cpu({{fact::kActiveCpuStoppedHot, b(true)}, {fact::kActiveCpuMaxZoneC, d(93)}}));
    CHECK(statusOf(hot, L"active.cpu.temperature") == Status::Possible);
    CHECK(find(hot, L"active.cpu.temperature")->category == Category::Thermal);
    const auto warm = eval(cpu({{fact::kActiveCpuStoppedHot, b(false)}, {fact::kActiveCpuMaxZoneC, d(61)}}));
    CHECK(statusOf(warm, L"active.cpu.temperature") == Status::Info);
    const auto blind = eval(cpu({{fact::kActiveCpuStoppedHot, b(false)}, {fact::kActiveCpuMaxZoneC, na(L"no ACPI thermal zone")}}));
    const Finding* f = find(blind, L"active.cpu.temperature");
    CHECK(f && f->status == Status::Unavailable);
    CHECK(f && f->explanation.find(L"kernel driver") != std::wstring::npos);
}

TEST_CASE("active rules: memory mismatches are confirmed; a clean run is OK only when complete") {
    const auto mem = [](std::int64_t bad, const wchar_t* end) {
        Component c = component(Category::Memory, L"mem", {{fact::kActiveMemMismatches, i(bad)}, {fact::kActiveMemTestedMb, i(4096)}, {fact::kActiveEnd, t(end)}});
        c.id = active::kMemoryId;
        return eval(std::move(c));
    };
    CHECK(statusOf(mem(1, L"completed"), L"active.memory.patterns") == Status::Confirmed);
    CHECK(statusOf(mem(0, L"completed"), L"active.memory.patterns") == Status::Ok);
    CHECK(statusOf(mem(0, L"cancelled by the user"), L"active.memory.patterns") == Status::Info);
    CHECK(find(mem(0, L"completed"), L"active.memory.patterns")->explanation.find(L"MemTest86") != std::wstring::npos);
}

TEST_CASE("active rules: disk read speed against its class") {
    const auto disk = [](Value seq, const wchar_t* cls, std::int64_t mb) {
        Component c = component(Category::Storage, L"disk", {{fact::kActiveDiskSeqMbps, seq}, {fact::kActiveDiskClass, t(cls)}, {fact::kActiveDiskFileMb, i(mb)}});
        c.id = active::kDiskId;
        return eval(std::move(c));
    };
    CHECK(statusOf(disk(d(90), L"SATA SSD", 1024), L"active.disk.read-speed") == Status::Possible);
    CHECK(statusOf(disk(d(520), L"SATA SSD", 1024), L"active.disk.read-speed") == Status::Ok);
    CHECK(statusOf(disk(d(400), L"NVMe SSD", 1024), L"active.disk.read-speed") == Status::Possible);
    CHECK(statusOf(disk(d(150), L"Hard disk (HDD)", 1024), L"active.disk.read-speed") == Status::Ok);
    CHECK(statusOf(disk(d(20), L"Unknown", 1024), L"active.disk.read-speed") == Status::Info);
    CHECK(statusOf(disk(d(20), L"SATA SSD", 64), L"active.disk.read-speed") == Status::Info);  // Too small to judge.
    CHECK(statusOf(disk(na(L"cancelled"), L"SATA SSD", 1024), L"active.disk.read-speed") == Status::Unavailable);
}

TEST_CASE("active rules: ignored for components that are not active tests, and listed in the catalogue") {
    Component c = component(Category::Processor, L"cpu", {{fact::kActiveCpuErrors, i(5)}, {fact::kActiveCpuUnits, i(10)}});
    CHECK(eval(c).empty());
    std::size_t listed = 0;
    for (const RuleInfo& r : ruleCatalog()) listed += std::wstring_view(r.id).substr(0, 7) == L"active." ? 1 : 0;
    CHECK(listed == activeTestRules().size());
}
