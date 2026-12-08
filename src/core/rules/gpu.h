// Graphics rules: temperature and throttling against the vendor's own limits, ECC memory
// errors, and driver age (heuristic). The PCIe link width rule lives in hardware.cpp.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

void evaluateGpu(const Report& report, std::vector<Finding>& out);
std::span<const RuleInfo> gpuRules();

}  // namespace pchc::rules
