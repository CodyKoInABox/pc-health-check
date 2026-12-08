// Stability rules over the event history, and cross-source correlation.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

// Per-event-type judgements from the counts in the scanned window.
void evaluateStability(const Report& report, std::vector<Finding>& out);

// Judgements that need two sources at once. Reads the findings already produced for the
// report (appended to `findings`), so it must run after the per-source rules.
void evaluateCorrelations(const Report& report, std::vector<Finding>& findings);

std::span<const RuleInfo> stabilityRules();

}  // namespace pchc::rules
