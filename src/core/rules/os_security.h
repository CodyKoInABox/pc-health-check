// Rules for Windows servicing and protection beyond the basic system rules: the last sfc
// result, Windows Update, antivirus state and signatures, UAC, SMBv1, memory integrity,
// BitLocker and activation. Facts come from the os_security collector.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

std::span<const RuleInfo> osSecurityRules();
void evaluateOsSecurity(const Report& report, std::vector<Finding>& out);

}  // namespace pchc::rules
