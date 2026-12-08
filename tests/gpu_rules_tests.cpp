#include "core/gpu/nvml_api.h"
#include "core/rules/gpu.h"
#include "core/rules/rules.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;
namespace nv = pchc::gpu::nvml;

namespace {

const Finding* run(std::initializer_list<Kv> facts, const wchar_t* id, std::vector<Finding>& out) {
    out.clear();
    evaluateGpu(reportOf({component(Category::Graphics, L"GPU", facts)}), out);
    return find(out, id);
}

Status statusOf(std::initializer_list<Kv> facts, const wchar_t* id) {
    std::vector<Finding> out;
    const Finding* f = run(facts, id, out);
    return f ? f->status : Status::Unavailable;
}

std::size_t countFor(std::initializer_list<Kv> facts, const wchar_t* id) {
    std::vector<Finding> out;
    run(facts, id, out);
    return countOf(out, id);
}

}  // namespace

TEST_CASE("gpu temperature: judged only against the card's own limits") {
    const Kv limits[] = {{fact::kGpuSlowdownTempC, i(95)}, {fact::kGpuShutdownTempC, i(98)}, {fact::kGpuMaxOperatingTempC, i(93)}};
    auto with = [&](std::int64_t t) {
        return statusOf({{fact::kGpuTemperatureC, i(t)}, limits[0], limits[1], limits[2]}, L"gpu.temperature");
    };
    CHECK(with(54) == Status::Ok);
    CHECK(with(92) == Status::Ok);
    CHECK(with(93) == Status::Possible);
    CHECK(with(95) == Status::Confirmed);
    CHECK(with(99) == Status::Confirmed);
    // No limits reported: shown, never judged against an invented number.
    CHECK(statusOf({{fact::kGpuTemperatureC, i(105)}}, L"gpu.temperature") == Status::Info);
    CHECK(statusOf({{fact::kGpuTemperatureC, na(L"Intel graphics expose no sensors")}}, L"gpu.temperature") == Status::Unavailable);
    CHECK(countFor({}, L"gpu.temperature") == 0);

    std::vector<Finding> out;
    const Finding* hot = run({{fact::kGpuTemperatureC, i(96)}, {fact::kGpuSlowdownTempC, i(95)}}, L"gpu.temperature", out);
    CHECK(hot && hot->title.find(L"slowdown limit (95") != std::wstring::npos);
}

TEST_CASE("gpu throttling: thermal and hardware slowdown are possible, power limit is info") {
    auto mask = [](std::uint64_t m) { return statusOf({{fact::kGpuClocksEventReasons, i(static_cast<std::int64_t>(m))}}, L"gpu.throttling"); };
    CHECK(mask(0) == Status::Ok);
    CHECK(mask(nv::kReasonGpuIdle) == Status::Ok);
    CHECK(mask(nv::kReasonSwPowerCap) == Status::Info);
    CHECK(mask(nv::kReasonHwThermalSlowdown) == Status::Possible);
    CHECK(mask(nv::kReasonSwThermalSlowdown | nv::kReasonSwPowerCap) == Status::Possible);
    CHECK(mask(nv::kReasonHwPowerBrakeSlowdown) == Status::Possible);
    CHECK(statusOf({{fact::kGpuClocksEventReasons, na(L"Not supported")}}, L"gpu.throttling") == Status::Unavailable);

    std::vector<Finding> out;
    const Finding* f = run({{fact::kGpuClocksEventReasons, i(static_cast<std::int64_t>(nv::kReasonHwThermalSlowdown))}},
                           L"gpu.throttling", out);
    CHECK(f && f->explanation.find(L"hardware thermal slowdown") != std::wstring::npos);
    CHECK(f && f->tags.has(Tag::Bottleneck));
}

TEST_CASE("gpu ECC: only cards with ECC on are judged") {
    CHECK(countFor({{fact::kGpuEccEnabled, b(false)}, {fact::kGpuEccUncorrectedAggregate, i(5)}}, L"gpu.ecc-errors") == 0);
    CHECK(statusOf({{fact::kGpuEccEnabled, b(true)}, {fact::kGpuEccUncorrectedAggregate, i(0)}, {fact::kGpuEccCorrectedAggregate, i(0)}},
                   L"gpu.ecc-errors") == Status::Ok);
    CHECK(statusOf({{fact::kGpuEccEnabled, b(true)}, {fact::kGpuEccUncorrectedAggregate, i(0)}, {fact::kGpuEccCorrectedAggregate, i(12)}},
                   L"gpu.ecc-errors") == Status::Info);
    CHECK(statusOf({{fact::kGpuEccEnabled, b(true)}, {fact::kGpuEccUncorrectedAggregate, i(1)}}, L"gpu.ecc-errors") == Status::Confirmed);
    CHECK(statusOf({{fact::kGpuEccEnabled, b(true)}, {fact::kGpuEccUncorrectedAggregate, i(0)}, {fact::kGpuEccUncorrectedVolatile, i(2)}},
                   L"gpu.ecc-errors") == Status::Confirmed);
}

TEST_CASE("gpu driver age: heuristic, possible at most") {
    CHECK(statusOf({{fact::kGpuDriverAgeDays, i(100)}}, L"gpu.driver-age") == Status::Ok);
    CHECK(statusOf({{fact::kGpuDriverAgeDays, i(729)}}, L"gpu.driver-age") == Status::Ok);
    CHECK(statusOf({{fact::kGpuDriverAgeDays, i(730)}}, L"gpu.driver-age") == Status::Possible);
    CHECK(statusOf({{fact::kGpuDriverAgeDays, i(5000)}}, L"gpu.driver-age") == Status::Possible);
    CHECK(statusOf({{fact::kGpuDriverAgeDays, na(L"no date")}}, L"gpu.driver-age") == Status::Unavailable);
}

TEST_CASE("gpu rules are in the catalogue and never duplicate the stability TDR finding") {
    std::size_t mine = 0;
    for (const RuleInfo& r : ruleCatalog()) mine += std::wstring_view(r.id).substr(0, 4) == L"gpu.";
    CHECK(mine == gpuRules().size() + 1);  // + gpu.pcie-link-width in the hardware family.
    const Report r = reportOf({component(Category::Graphics, L"GPU", {{fact::kEventsGpuResets, i(4)}})});
    for (const Finding& f : evaluateRules(r)) CHECK(f.ruleId != L"stability.gpu-resets");
}
