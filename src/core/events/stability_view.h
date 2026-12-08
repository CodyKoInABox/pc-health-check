// Rows for the Stability tab: every incident and crash dump newest first, plus a row for
// each thing that could not be checked. Pure; the UI only formats the local time.
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/model.h"

namespace pchc::events {

struct StabilityRow {
    std::optional<std::int64_t> timeUnixMs;  // None for notes and "could not check" rows.
    std::wstring type;                       // "Bug check", "Crash dump", "Not checked"...
    std::wstring source;                     // Provider, or the file / log that was looked at.
    std::wstring eventId;                    // Empty when not an event.
    std::wstring details;
    Status status = Status::Info;  // Icon: how serious this kind of record is on its own.
    std::optional<std::size_t> component;  // Index into Report::components, for the details pane.
};

std::vector<StabilityRow> stabilityRows(const Report& report);

// Full text for the details pane. `localTime` renders a UTC instant in the user's time zone.
std::wstring describeStabilityComponent(const Component& c, const std::function<std::wstring(std::int64_t)>& localTime);

}  // namespace pchc::events
