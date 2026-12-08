#include "core/rules/storage.h"
#include "rules_test_support.h"
#include "test_support.h"

#include <optional>

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

std::vector<Finding> evaluate(Component c) {
    std::vector<Finding> out;
    evaluateStorage(reportOf({std::move(c)}), out);
    return out;
}

// For helpers that evaluate and look up in one go: returns a copy, because the findings vector
// is a temporary that is gone once the helper returns (a pointer into it would dangle).
std::optional<Finding> findOwned(const std::vector<Finding>& findings, const wchar_t* ruleId) {
    const Finding* f = find(findings, ruleId);
    return f ? std::optional<Finding>(*f) : std::nullopt;
}

Component nvme(std::initializer_list<Kv> facts) {
    Component c = component(Category::Storage, L"Disk 0: Test NVMe", facts);
    c.properties.push_back(prop({fact::kDiskMediaType, t(L"NVMe")}));
    return c;
}

}  // namespace

TEST_CASE("storage: a component with no known facts yields no findings") {
    CHECK(evaluate(component(Category::Storage, L"Disk 0", {})).empty());
}

TEST_CASE("storage: rules ignore other categories") {
    std::vector<Finding> out;
    evaluateStorage(reportOf({component(Category::Memory, L"RAM", {{fact::kSmartOverallPassed, b(false)}})}), out);
    CHECK(out.empty());
}

TEST_CASE("storage: SMART overall failed is confirmed, passed is ok") {
    const auto bad = evaluate(component(Category::Storage, L"D", {{fact::kSmartOverallPassed, b(false)}}));
    CHECK(bad.size() == 1);
    CHECK(bad[0].status == Status::Confirmed);
    CHECK(!bad[0].recommendation.empty());
    CHECK(bad[0].evidence.size() == 1);
    const auto good = evaluate(component(Category::Storage, L"D", {{fact::kSmartOverallPassed, b(true)}}));
    CHECK(good[0].status == Status::Ok);
    CHECK(good[0].recommendation.empty());
}

TEST_CASE("storage: unavailable SMART data is reported as could-not-verify with the reason") {
    const auto out = evaluate(component(Category::Storage, L"D", {{fact::kSmartOverallPassed, na(L"needs administrator rights")}}));
    CHECK(out.size() == 1);
    CHECK(out[0].status == Status::Unavailable);
    CHECK(out[0].explanation.find(L"needs administrator rights") != std::wstring::npos);
}

TEST_CASE("storage: a drive with no readable health data says so instead of staying silent") {
    // Real PC, standard user: a USB SSD whose SMART needs administrator rights produced no finding.
    const auto out = evaluate(component(Category::Storage, L"Disk 2",
                                        {{fact::kDiskHealthData, na(L"Requires administrator rights (Tools > Restart as Administrator)")}}));
    CHECK(out.size() == 1);
    CHECK(out[0].ruleId == L"storage.health-data" && out[0].status == Status::Unavailable);
    CHECK(out[0].explanation.find(L"Requires administrator rights") != std::wstring::npos);
}

TEST_CASE("storage: NVMe critical warning bits are named and confirmed") {
    const auto none = evaluate(nvme({{fact::kNvmeCriticalWarning, i(0)}}));
    CHECK(find(none, L"storage.nvme.critical-warning")->status == Status::Ok);
    const auto bad = evaluate(nvme({{fact::kNvmeCriticalWarning, i(0x08 | 0x01)}}));
    const Finding* f = find(bad, L"storage.nvme.critical-warning");
    CHECK(f && f->status == Status::Confirmed);
    CHECK(f->explanation.find(L"read-only") != std::wstring::npos);
    CHECK(f->explanation.find(L"spare") != std::wstring::npos);
    CHECK(f->explanation.find(L"temperature") == std::wstring::npos);
}

TEST_CASE("storage: NVMe percentage used thresholds") {
    const auto at = [](double v) {
        return findOwned(evaluate(nvme({{fact::kNvmePercentageUsed, d(v)}})), L"storage.nvme.percentage-used");
    };
    CHECK(at(3)->status == Status::Ok);
    CHECK(at(79)->status == Status::Ok);
    CHECK(at(80)->status == Status::Possible);
    CHECK(at(99)->status == Status::Possible);
    CHECK(at(100)->status == Status::Confirmed);
    CHECK(at(255)->status == Status::Confirmed);
    CHECK(at(3)->tags.has(Tag::Wear));
}

TEST_CASE("storage: NVMe spare at or below the threshold is confirmed") {
    const auto at = [](double spare) {
        return findOwned(evaluate(nvme({{fact::kNvmeAvailableSparePct, d(spare)}, {fact::kNvmeSpareThresholdPct, d(10)}})),
                    L"storage.nvme.available-spare");
    };
    CHECK(at(100)->status == Status::Ok);
    CHECK(at(11)->status == Status::Ok);
    CHECK(at(10)->status == Status::Confirmed);
    CHECK(at(4)->status == Status::Confirmed);
}

TEST_CASE("storage: NVMe spare needs both values; a missing threshold gives no verdict") {
    CHECK(evaluate(nvme({{fact::kNvmeAvailableSparePct, d(50)}})).empty());
}

TEST_CASE("storage: NVMe media errors") {
    CHECK(find(evaluate(nvme({{fact::kNvmeMediaErrors, i(0)}})), L"storage.nvme.media-errors")->status == Status::Ok);
    const auto out = evaluate(nvme({{fact::kNvmeMediaErrors, i(2)}}));
    const Finding* f = find(out, L"storage.nvme.media-errors");
    CHECK(f->status == Status::Possible);
    CHECK(f->title.find(L"2 ") == 0);
}

TEST_CASE("storage: ATA counters are possible when non-zero, ok at zero") {
    const auto out = evaluate(component(Category::Storage, L"D",
                                        {{fact::kAtaReallocatedSectors, i(24)},
                                         {fact::kAtaPendingSectors, i(0)},
                                         {fact::kAtaCrcErrors, i(5)}}));
    CHECK(find(out, L"storage.ata.reallocated-sectors")->status == Status::Possible);
    CHECK(find(out, L"storage.ata.pending-sectors")->status == Status::Ok);
    const Finding* crc = find(out, L"storage.ata.crc-errors");
    CHECK(crc->status == Status::Possible);
    CHECK(crc->tags.has(Tag::Maintenance));
    CHECK(!crc->tags.has(Tag::Wear));
    CHECK(find(out, L"storage.ata.reallocated-sectors")->tags.has(Tag::Wear));
}

TEST_CASE("storage: failing ATA attributes are confirmed and named") {
    const auto bad = evaluate(component(Category::Storage, L"D", {{fact::kAtaFailingAttributes, t(L"Reallocated_Sector_Ct")}}));
    CHECK(bad[0].status == Status::Confirmed);
    CHECK(bad[0].title.find(L"Reallocated_Sector_Ct") != std::wstring::npos);
    const auto good = evaluate(component(Category::Storage, L"D", {{fact::kAtaFailingAttributes, t(L"")}}));
    CHECK(good[0].status == Status::Ok);
}

TEST_CASE("storage: SATA SSD life uses the NVMe early warning, counted down") {
    const auto at = [](std::int64_t left) {
        return evaluate(component(Category::Storage, L"D", {{fact::kAtaSsdLifeRemainingPct, i(left)}}))[0];
    };
    CHECK(at(93).status == Status::Ok);
    CHECK(at(21).status == Status::Ok);
    CHECK(at(20).status == Status::Possible);
    CHECK(at(2).status == Status::Possible);
    CHECK(at(1).status == Status::Confirmed);
    CHECK(at(1).tags.has(Tag::Wear));
    const auto u = evaluate(component(Category::Storage, L"D", {{fact::kAtaSsdLifeRemainingPct, Value{Unavailable{L"x"}}}}));
    CHECK(u.size() == 1 && u[0].status == Status::Unavailable);
}

TEST_CASE("storage: temperature uses the drive's own limits first") {
    const auto at = [](double v) {
        return findOwned(evaluate(nvme({{fact::kDiskTemperatureC, d(v)},
                                   {fact::kNvmeWarningTempC, d(75)},
                                   {fact::kNvmeCriticalTempC, d(80)}})),
                    L"storage.temperature");
    };
    CHECK(at(50)->status == Status::Ok);
    CHECK(at(75)->status == Status::Possible);
    CHECK(at(80)->status == Status::Confirmed);
}

TEST_CASE("storage: temperature falls back to vendor limits by media type") {
    const auto at = [](const wchar_t* media, double v) {
        return findOwned(evaluate(component(Category::Storage, L"D", {{fact::kDiskTemperatureC, d(v)}, {fact::kDiskMediaType, t(media)}})),
                    L"storage.temperature");
    };
    CHECK(at(L"HDD", 59)->status == Status::Ok);
    CHECK(at(L"HDD", 60)->status == Status::Possible);
    CHECK(at(L"SSD", 65)->status == Status::Ok);
    CHECK(at(L"SSD", 70)->status == Status::Possible);
}

TEST_CASE("storage: temperature without any known limit is information, not a verdict") {
    const auto out = evaluate(component(Category::Storage, L"D", {{fact::kDiskTemperatureC, d(88)}}));
    CHECK(out[0].status == Status::Info);
}

TEST_CASE("storage: volume free space thresholds") {
    const auto at = [](double pct, double bytes) {
        return findOwned(evaluate(component(Category::Storage, L"C:", {{fact::kVolumeFreePct, d(pct)}, {fact::kVolumeFreeBytes, d(bytes)}})),
                    L"storage.volume.free-space");
    };
    constexpr double GiB = 1024.0 * 1024 * 1024;
    CHECK(at(35, 100 * GiB)->status == Status::Ok);
    CHECK(at(10, 50 * GiB)->status == Status::Ok);
    CHECK(at(9.9, 50 * GiB)->status == Status::Possible);
    CHECK(at(0.2, 0.5 * GiB)->status == Status::Confirmed);
    CHECK(at(0.2, 0.5 * GiB)->tags.has(Tag::Maintenance));
}

TEST_CASE("storage: every emitted rule id is in the rule table") {
    const auto out = evaluate(nvme({{fact::kSmartOverallPassed, b(false)}, {fact::kNvmeCriticalWarning, i(1)},
                                    {fact::kNvmePercentageUsed, d(90)}, {fact::kNvmeAvailableSparePct, d(5)},
                                    {fact::kNvmeSpareThresholdPct, d(10)}, {fact::kNvmeMediaErrors, i(1)},
                                    {fact::kAtaReallocatedSectors, i(1)}, {fact::kAtaReportedUncorrectable, i(1)},
                                    {fact::kAtaPendingSectors, i(1)}, {fact::kAtaOfflineUncorrectable, i(1)},
                                    {fact::kAtaCrcErrors, i(1)}, {fact::kAtaFailingAttributes, t(L"x")},
                                    {fact::kAtaSsdLifeRemainingPct, i(10)},
                                    {fact::kDiskTemperatureC, d(90)}, {fact::kVolumeFreePct, d(1)},
                                    {fact::kDiskHealthData, na(L"x")}}));
    CHECK(out.size() == storageRules().size());
    for (const Finding& f : out) {
        bool known = false;
        for (const RuleInfo& r : storageRules()) known = known || f.ruleId == r.id;
        CHECK(known);
    }
}
