// Device and driver rules: Device Manager problem codes, missing drivers, old vendor drivers,
// unsigned drivers and network links that run below what the adapter can do.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

void evaluateDevices(const Report& report, std::vector<Finding>& out);
std::span<const RuleInfo> deviceRules();

}  // namespace pchc::rules
