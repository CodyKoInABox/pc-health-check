// Rules engine entry point: turns the facts and collector runs of a Report into findings.
//
//   facts (components)  ->  per-family rules  ->  correlations  ->  findings
//   collector runs      ->  coverage rules    ->  findings
//
// Everything here is pure: the same report always yields the same findings.
#pragma once

#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

// All findings the rules derive from `report`, without modifying it. Findings that
// collectors emitted themselves are left alone and are visible to correlation rules.
std::vector<Finding> evaluateRules(const Report& report);

// Appends `evaluateRules(report)` to `report.findings`. Idempotent: findings that an earlier
// call added (rule ids from the catalog) are replaced rather than duplicated.
void applyRules(Report& report);

// Every rule, for documentation and tests.
std::vector<RuleInfo> ruleCatalog();

}  // namespace pchc::rules
