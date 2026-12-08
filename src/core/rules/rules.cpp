#include "core/rules/rules.h"

#include <algorithm>
#include <iterator>

#include "core/rules/config.h"
#include "core/rules/active.h"
#include "core/rules/coverage.h"
#include "core/rules/devices.h"
#include "core/rules/gpu.h"
#include "core/rules/hardware.h"
#include "core/rules/os_security.h"
#include "core/rules/power.h"
#include "core/rules/network.h"
#include "core/rules/services.h"
#include "core/rules/stability.h"
#include "core/rules/storage.h"
#include "core/rules/system.h"

namespace pchc::rules {

std::vector<RuleInfo> ruleCatalog() {
    std::vector<RuleInfo> all;
    for (std::span<const RuleInfo> family : {storageRules(), hardwareRules(), gpuRules(), stabilityRules(), systemRules(), deviceRules(), osSecurityRules(), powerRules(), configRules(), activeTestRules(), servicesRules(), networkRules(), coverageRules()})
        all.insert(all.end(), family.begin(), family.end());
    return all;
}

namespace {

bool isRuleFinding(const Finding& f, const std::vector<RuleInfo>& catalog) {
    return std::any_of(catalog.begin(), catalog.end(), [&](const RuleInfo& r) { return f.ruleId == r.id; });
}

}  // namespace

std::vector<Finding> evaluateRules(const Report& report) {
    const std::vector<RuleInfo> catalog = ruleCatalog();

    std::vector<Finding> generated;
    evaluateStorage(report, generated);
    evaluateHardware(report, generated);
    evaluateGpu(report, generated);
    evaluateStability(report, generated);
    evaluateSystem(report, generated);
    evaluateDevices(report, generated);
    evaluateOsSecurity(report, generated);
    evaluatePower(report, generated);
    evaluateConfig(report, generated);
    evaluateActiveTests(report, generated);
    evaluateServices(report, generated);
    evaluateNetwork(report, generated);
    evaluateCoverage(report, generated);

    // Correlations look at everything known so far: collector findings plus rule findings.
    std::vector<Finding> view;
    for (const Finding& f : report.findings)
        if (!isRuleFinding(f, catalog)) view.push_back(f);
    view.insert(view.end(), generated.begin(), generated.end());
    const std::size_t before = view.size();
    evaluateCorrelations(report, view);
    generated.insert(generated.end(), std::make_move_iterator(view.begin() + static_cast<std::ptrdiff_t>(before)),
                     std::make_move_iterator(view.end()));
    return generated;
}

void applyRules(Report& report) {
    const std::vector<RuleInfo> catalog = ruleCatalog();
    std::vector<Finding> derived = evaluateRules(report);
    std::erase_if(report.findings, [&](const Finding& f) { return isRuleFinding(f, catalog); });
    report.findings.insert(report.findings.end(), std::make_move_iterator(derived.begin()),
                           std::make_move_iterator(derived.end()));
}

}  // namespace pchc::rules
