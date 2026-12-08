// Rules for the configuration collector: how many programs start with Windows, display
// refresh rate, Game Mode / GPU scheduling / visual effects (information) and NVMe PCIe
// links. Power plan and firmware age live in the system rules; memory speed, GPU link width
// and free space in their own families.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

std::span<const RuleInfo> configRules();
void evaluateConfig(const Report& report, std::vector<Finding>& out);

}  // namespace pchc::rules
