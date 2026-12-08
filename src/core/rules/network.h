// Rules for the network adapter collector: error and discard counters, repeated driver resets,
// Wi-Fi link and the DHCP/DNS configuration. Link speed and duplex are judged by the device rules
// (Devices page) and are not repeated here. No rule makes a network request.
#pragma once

#include <span>
#include <vector>

#include "core/model.h"
#include "core/rules/rule.h"

namespace pchc::rules {

std::span<const RuleInfo> networkRules();
void evaluateNetwork(const Report& report, std::vector<Finding>& out);

}  // namespace pchc::rules
