// Rules for the services collector: automatic services stopped with an error, repeated Service
// Control Manager crash and start-failure events, core Windows services set to Disabled, and
// third-party services whose executable is missing. The Windows Update service itself is judged
// by the OS rules (os.update-service) and is not in the core list here.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

std::span<const RuleInfo> servicesRules();
void evaluateServices(const Report& report, std::vector<Finding>& out);

}  // namespace pchc::rules
