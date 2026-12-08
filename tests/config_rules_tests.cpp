#include "core/rules/config.h"
#include "core/rules/facts.h"
#include "core/rules/rules.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

constexpr Status kNone = static_cast<Status>(255);

const Finding* run(std::initializer_list<Kv> facts, const wchar_t* id, std::vector<Finding>& keep,
                   Category cat = Category::Configuration) {
    keep = evaluateRules(reportOf({component(cat, L"X", facts)}));
    return find(keep, id);
}

Status cfg(std::initializer_list<Kv> facts, const wchar_t* id) {
    std::vector<Finding> keep;
    const Finding* f = run(facts, id, keep);
    return f ? f->status : kNone;
}

}  // namespace

TEST_CASE("config rules: startup programs are information until the heuristic count") {
    CHECK(cfg({{fact::kCfgStartupEnabled, i(12)}, {fact::kCfgStartupComplete, b(true)}}, L"config.startup-programs") == Status::Info);
    CHECK(cfg({{fact::kCfgStartupEnabled, i(25)}}, L"config.startup-programs") == Status::Possible);
    CHECK(cfg({{fact::kCfgStartupEnabled, na(L"denied")}}, L"config.startup-programs") == Status::Unavailable);
    CHECK(cfg({}, L"config.startup-programs") == kNone);
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kCfgStartupEnabled, i(7)}, {fact::kCfgStartupComplete, b(false)}}, L"config.startup-programs", keep);
    CHECK(f);
    if (!(f)) return;
    CHECK(f->title.starts_with(L"At least 7"));
    const Finding* many = run({{fact::kCfgStartupEnabled, i(30)}}, L"config.startup-programs", keep);
    CHECK(many);
    if (!(many)) return;
    CHECK(many->tags.has(Tag::Bottleneck));
}

TEST_CASE("config rules: display refresh below the best mode at the same resolution") {
    CHECK(cfg({{fact::kDisplayRefreshHz, i(60)}, {fact::kDisplayMaxRefreshHz, i(144)}}, L"config.display-refresh") == Status::Possible);
    CHECK(cfg({{fact::kDisplayRefreshHz, i(59)}, {fact::kDisplayMaxRefreshHz, i(60)}}, L"config.display-refresh") == Status::Ok);
    CHECK(cfg({{fact::kDisplayRefreshHz, i(144)}, {fact::kDisplayMaxRefreshHz, i(144)}}, L"config.display-refresh") == Status::Ok);
    CHECK(cfg({{fact::kDisplayRefreshHz, i(60)}, {fact::kDisplayMaxRefreshHz, na(L"no modes")}}, L"config.display-refresh") == kNone);
    CHECK(cfg({{fact::kDisplayRefreshHz, na(L"no desktop")}}, L"config.display-refresh") == Status::Unavailable);
}

TEST_CASE("config rules: graphics settings are information only") {
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kCfgGameMode, t(L"On")}, {fact::kCfgGpuScheduling, t(L"Off")}, {fact::kCfgVisualEffects, na(L"x")}},
                           L"config.graphics-settings", keep);
    CHECK(f);
    if (!(f)) return;
    CHECK(f->status == Status::Info);
    CHECK(f->title == L"Game Mode: On \u00B7 GPU scheduling: Off");
    CHECK(cfg({}, L"config.graphics-settings") == kNone);
}

TEST_CASE("config rules: NVMe link width is judged, generation is information") {
    CHECK(cfg({{fact::kPcieLinkWidth, i(2)}, {fact::kPcieMaxLinkWidth, i(4)}}, L"config.nvme-link") == Status::Possible);
    CHECK(cfg({{fact::kPcieLinkWidth, i(4)}, {fact::kPcieMaxLinkWidth, i(4)}, {fact::kPcieLinkGen, i(3)}, {fact::kPcieMaxLinkGen, i(4)}},
              L"config.nvme-link") == Status::Info);
    CHECK(cfg({{fact::kPcieLinkWidth, i(4)}, {fact::kPcieMaxLinkWidth, i(4)}, {fact::kPcieLinkGen, i(4)}, {fact::kPcieMaxLinkGen, i(4)}},
              L"config.nvme-link") == Status::Ok);
    CHECK(cfg({{fact::kPcieLinkWidth, na(L"SetupAPI failed")}}, L"config.nvme-link") == Status::Unavailable);
    CHECK(cfg({{fact::kPcieLinkWidth, i(4)}}, L"config.nvme-link") == kNone);
}

TEST_CASE("config rules: only configuration components are judged") {
    std::vector<Finding> keep;
    CHECK(run({{fact::kDisplayRefreshHz, i(60)}, {fact::kDisplayMaxRefreshHz, i(144)}}, L"config.display-refresh", keep,
              Category::Graphics) == nullptr);
}

TEST_CASE("config rules: very old firmware is a possible maintenance item") {
    CHECK(cfg({{fact::kBiosAgeYears, d(11.0)}}, L"config.bios-age") == Status::Possible);
    CHECK(cfg({{fact::kBiosAgeYears, d(6.0)}}, L"config.bios-age") == Status::Info);
    CHECK(cfg({{fact::kBiosAgeYears, d(2.0)}}, L"config.bios-age") == Status::Ok);
}
