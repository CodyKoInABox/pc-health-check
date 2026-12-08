// Network driver events in the System log, grouped per adapter or driver:
//   Microsoft-Windows-NDIS 10400  "The network interface ... has begun resetting"
//       (EventData: IfGuid, AdapterName, ResetReason, ResetCount) - Windows reset the adapter;
//   Netwtw* 5002  "Has determined that the network adapter is not functioning properly" - Intel
//       Wi-Fi driver (Netwtw04...Netwtw14) detected a failure and reset the radio;
//   e1d* 27  "Network link is disconnected" - Intel Ethernet driver (e1dexpress...) lost the link.
// The first two are driver resets. The last is a link loss: it is also logged when a cable is
// unplugged on purpose, so it is only ever counted, never judged. Anything else is ignored.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/events/event_record.h"

namespace pchc::network {

inline constexpr int kNetworkEventDays = 30;

enum class NetworkEventKind : std::uint8_t { DriverReset, LinkLost };

struct NetworkEvent {
    NetworkEventKind kind = NetworkEventKind::DriverReset;
    std::wstring provider;     // "Microsoft-Windows-NDIS", "Netwtw14", "e1dexpress"
    std::wstring adapterGuid;  // NDIS only: normalized interface GUID; empty otherwise.
    std::wstring adapterName;  // NDIS only: the adapter name as logged; empty otherwise.
    std::int64_t timeUnixMs = 0;
    std::uint32_t eventId = 0;
};

std::optional<NetworkEvent> classifyNetworkEvent(const events::EventRecord& record);

// Structured XPath for the System log. The provider test for the vendor ids happens in
// `classifyNetworkEvent` (the XPath subset the event log accepts has no prefix match).
std::wstring networkEventQuery(int days);

struct NetworkEventGroup {
    std::wstring key;   // Lower-case adapter GUID, adapter name or provider: what events are grouped by.
    std::wstring name;  // "Intel(R) Ethernet Connection (17) I219-LM", or "Intel Wi-Fi driver (Netwtw14)".
    std::wstring adapterGuid, adapterName;  // As in the NDIS events; empty for vendor drivers.
    int resets = 0;
    int linkLost = 0;
    std::optional<std::int64_t> firstSeen, lastSeen;

    int total() const { return resets + linkLost; }
};

// One group per adapter (NDIS events, by interface GUID, else adapter name) or per vendor driver
// (by provider). Most events first, then by name. Older than `days` before `nowMs` is dropped;
// events dated after it still count.
std::vector<NetworkEventGroup> groupNetworkEvents(const std::vector<NetworkEvent>& events, std::int64_t nowMs,
                                                  int days = kNetworkEventDays);

}  // namespace pchc::network
