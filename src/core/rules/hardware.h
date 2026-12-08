// Hardware rules for memory, processor, graphics and battery.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

void evaluateHardware(const Report& report, std::vector<Finding>& out);
std::span<const RuleInfo> hardwareRules();

}  // namespace pchc::rules
