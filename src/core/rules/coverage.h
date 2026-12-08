// "What could not be checked": turns collector runs that did not finish into findings, so
// the Summary can list them next to the data that is missing.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

// Category a collector id belongs to ("storage.smart" -> Storage). Unknown prefixes map to
// System. Ids follow the layout in docs/ARCHITECTURE.md (`<family>.<source>`).
Category categoryForCollectorId(std::wstring_view collectorId);

// One Unavailable finding per run that was skipped, failed, cancelled or only partial.
// Opt-in active tests (ids starting with "active.") that were simply not selected are not
// "unverified": the user did not ask for them, so they produce nothing.
void evaluateCoverage(const Report& report, std::vector<Finding>& out);

std::span<const RuleInfo> coverageRules();

}  // namespace pchc::rules
