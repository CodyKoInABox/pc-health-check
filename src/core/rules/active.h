// Rules for the opt-in active tests (components "active/..."): computation errors and clock
// behaviour under CPU load, the temperature guard, memory pattern mismatches and the disk read
// speed against its class. They only apply when the user ran a test.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

void evaluateActiveTests(const Report& report, std::vector<Finding>& out);
std::span<const RuleInfo> activeTestRules();

}  // namespace pchc::rules
