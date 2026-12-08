// Turns what the services collector read (the Service Control Manager's list and the System log's
// service failure events) into report components with the rule facts of core/rules/facts.h.
// Pure. Only services that need a look get a component of their own; everything else is counted
// in "services/summary".
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/model.h"
#include "core/result.h"
#include "core/services/service_events.h"
#include "core/services/service_info.h"

namespace pchc::services {

// Every component this collector builds has an id starting with this ("services/...").
inline constexpr std::wstring_view kServicesIdPrefix = L"services/";

struct ServicesInputs {
    Result<std::vector<ServiceSnapshot>> scan;
    Result<std::vector<ServiceEventGroup>> events;  // Grouped, inside the window.
    bool eventsCapped = false;                      // More records existed than were read.
    int eventDays = kServiceEventDays;
};

// "services/<16 hex>": one-way FNV-1a 64 of the lower-cased key (service key name, or the logged
// name for an event-only entry), so reports of the same PC compare.
std::wstring serviceComponentId(std::wstring_view key);

std::vector<Component> buildServicesComponents(const ServicesInputs& in);

// Display label of a property key; the key itself when it is not one of ours.
std::wstring propertyLabel(const std::wstring& key);

}  // namespace pchc::services
