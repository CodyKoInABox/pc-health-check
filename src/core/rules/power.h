// Battery and power rules: no battery (desktop), charge cycles, a processor speed cap on mains
// power, Fast Startup. Battery wear itself lives with the other hardware rules (hardware.cpp).
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

void evaluatePower(const Report& report, std::vector<Finding>& out);
std::span<const RuleInfo> powerRules();

}  // namespace pchc::rules
