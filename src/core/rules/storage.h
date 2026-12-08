// Storage rules: drive self-reported health, wear, error counters, temperature, free space.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

void evaluateStorage(const Report& report, std::vector<Finding>& out);
std::span<const RuleInfo> storageRules();

}  // namespace pchc::rules
