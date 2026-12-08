#include "core/rules/system.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

std::vector<Finding> evaluate(Category cat, std::initializer_list<Kv> facts) {
    std::vector<Finding> out;
    evaluateSystem(reportOf({component(cat, L"Test", facts)}), out);
    return out;
}

constexpr const wchar_t* kSaver = L"a1841308-3541-4fab-bc81-f71556f20b4a";
constexpr const wchar_t* kBalanced = L"381b4222-f694-41f0-9685-ff5bb260df2e";

}  // namespace

TEST_CASE("os: pending restart is a possible maintenance item") {
    const auto yes = evaluate(Category::OsIntegrity, {{fact::kOsPendingReboot, b(true)}});
    CHECK(yes[0].status == Status::Possible);
    CHECK(yes[0].tags.has(Tag::Maintenance));
    CHECK(evaluate(Category::OsIntegrity, {{fact::kOsPendingReboot, b(false)}})[0].status == Status::Ok);
}

TEST_CASE("os: a corrupt component store is confirmed and the fix is only recommended, never run") {
    const auto bad = evaluate(Category::OsIntegrity, {{fact::kOsComponentStoreCorrupt, b(true)}});
    CHECK(bad[0].status == Status::Confirmed);
    CHECK(bad[0].recommendation.find(L"never runs repairs") != std::wstring::npos);
    CHECK(evaluate(Category::OsIntegrity, {{fact::kOsComponentStoreCorrupt, b(false)}})[0].status == Status::Ok);
}

TEST_CASE("os: a component store check that needs admin is could-not-verify") {
    const auto out = evaluate(Category::OsIntegrity, {{fact::kOsComponentStoreCorrupt, na(L"needs administrator rights")}});
    CHECK(out[0].status == Status::Unavailable);
}

TEST_CASE("security: protections that are off are possible, tagged Security") {
    const auto out = evaluate(Category::Security, {{fact::kSecDefenderRealtime, b(false)},
                                                   {fact::kSecFirewallAllProfiles, b(true)},
                                                   {fact::kSecSecureBoot, b(false)}});
    CHECK(find(out, L"security.defender")->status == Status::Possible);
    CHECK(find(out, L"security.firewall")->status == Status::Ok);
    CHECK(find(out, L"security.secure-boot")->status == Status::Possible);
    CHECK(find(out, L"security.defender")->tags.has(Tag::Security));
    CHECK(find(out, L"security.defender")->explanation.find(L"another antivirus") != std::wstring::npos);
}

TEST_CASE("config: Power saver on mains is possible; Balanced or battery is ok") {
    CHECK(evaluate(Category::Configuration, {{fact::kPowerPlanGuid, t(kSaver)}, {fact::kPowerOnAc, b(true)}})[0].status == Status::Possible);
    CHECK(evaluate(Category::Configuration, {{fact::kPowerPlanGuid, t(kSaver)}, {fact::kPowerOnAc, b(false)}})[0].status == Status::Ok);
    CHECK(evaluate(Category::Configuration, {{fact::kPowerPlanGuid, t(kBalanced)}, {fact::kPowerOnAc, b(true)}})[0].status == Status::Ok);
}

TEST_CASE("config: power plan needs both facts") {
    CHECK(evaluate(Category::Configuration, {{fact::kPowerPlanGuid, t(kSaver)}}).empty());
}

TEST_CASE("config: firmware age is information from five years, never a problem") {
    CHECK(evaluate(Category::Configuration, {{fact::kBiosAgeYears, d(4.9)}})[0].status == Status::Ok);
    const auto old = evaluate(Category::Configuration, {{fact::kBiosAgeYears, d(5)}});
    CHECK(old[0].status == Status::Info);
    CHECK(old[0].explanation.find(L"cannot tell whether an update exists") != std::wstring::npos);
}

TEST_CASE("system: every emitted rule id is in the rule table") {
    std::vector<Finding> out;
    evaluateSystem(reportOf({component(Category::OsIntegrity, L"OS", {{fact::kOsPendingReboot, b(true)}, {fact::kOsComponentStoreCorrupt, b(true)}}),
                             component(Category::Security, L"Sec", {{fact::kSecDefenderRealtime, b(false)}, {fact::kSecFirewallAllProfiles, b(false)}, {fact::kSecSecureBoot, b(false)}}),
                             component(Category::Configuration, L"Cfg", {{fact::kPowerPlanGuid, t(kSaver)}, {fact::kPowerOnAc, b(true)}, {fact::kBiosAgeYears, d(9)}})}),
                   out);
    CHECK(out.size() == systemRules().size());
    for (const Finding& f : out) {
        bool known = false;
        for (const RuleInfo& r : systemRules()) known = known || f.ruleId == r.id;
        CHECK(known);
    }
}
