// OS integrity, security and configuration rules.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

void evaluateSystem(const Report& report, std::vector<Finding>& out);
std::span<const RuleInfo> systemRules();

}  // namespace pchc::rules
