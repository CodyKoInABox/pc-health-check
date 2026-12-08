// Turns what the network collector read (the physical adapters' counters, media state, IP
// configuration and Wi-Fi link, plus the System log's driver events) into report components with
// the rule facts of core/rules/facts.h. Pure.
#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "core/model.h"
#include "core/network/adapter_info.h"
#include "core/network/network_events.h"
#include "core/result.h"

namespace pchc::network {

// Every component this collector builds has an id starting with this ("network/...").
inline constexpr std::wstring_view kNetworkIdPrefix = L"network/";

struct NetworkInputs {
    Result<std::vector<AdapterSnapshot>> adapters;
    Result<std::vector<NetworkEventGroup>> events;  // Grouped, inside the window.
    bool eventsCapped = false;                      // More records existed than were read.
    int eventDays = kNetworkEventDays;
};

// "network/<16 hex>": one-way FNV-1a 64 of the lower-cased key (interface GUID, or the driver key
// of an event-only group), so reports of the same PC compare.
std::wstring networkComponentId(std::wstring_view key);

// "network/summary", one component per adapter, and one per event group that matches no adapter.
std::vector<Component> buildNetworkComponents(const NetworkInputs& in);

// Display label of a property key; the key itself when it is not one of ours.
std::wstring propertyLabel(const std::wstring& key);

}  // namespace pchc::network
