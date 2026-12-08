// Service Control Manager events in the System log: services that crashed (7031, 7034) and
// services that failed to start or stopped with an error (7000, 7009, 7023), grouped per service.
//
// Parameters (Microsoft-Windows-Services manifest, see docs/SERVICES.md): 7000, 7023, 7031 and 7034
// carry the service's display name in param1; 7009 carries the timeout in param1 and the name in
// param2. Anything else is ignored rather than guessed at.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/events/event_record.h"

namespace pchc::services {

inline constexpr int kServiceEventDays = 30;

enum class ServiceEventKind : std::uint8_t { Crash, StartFailure };

struct ServiceEvent {
    ServiceEventKind kind = ServiceEventKind::Crash;
    std::wstring name;  // As logged (the display name).
    std::int64_t timeUnixMs = 0;
    std::uint32_t eventId = 0;
};

std::optional<ServiceEvent> classifyServiceEvent(const events::EventRecord& record);

// Structured XPath for EvtQuery on the System log: SCM records with the five ids, newer than `days`.
std::wstring serviceEventQuery(int days);

struct ServiceEventGroup {
    std::wstring name;  // The most recent spelling.
    int crashes = 0;
    int startFailures = 0;
    std::optional<std::int64_t> firstSeen, lastSeen;

    int total() const { return crashes + startFailures; }
};

// One group per service (case-insensitive), most events first, then by name. Events older than
// `days` before `nowMs` are dropped; events dated after it (clock changes) still count.
std::vector<ServiceEventGroup> groupServiceEvents(const std::vector<ServiceEvent>& events, std::int64_t nowMs,
                                                  int days = kServiceEventDays);

}  // namespace pchc::services
