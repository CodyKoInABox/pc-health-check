// One event log record, decoded from the XML that EvtRender(EvtRenderEventXml) returns.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/result.h"

namespace pchc::events {

// Standard event levels (winmeta.xml). 0 means "log always" / not set.
enum class Level : std::uint8_t { Unset = 0, Critical = 1, Error = 2, Warning = 3, Information = 4, Verbose = 5 };

struct EventRecord {
    std::wstring channel;   // "System", "Application"...
    std::wstring provider;  // Provider Name, e.g. "Microsoft-Windows-Kernel-Power".
    std::uint32_t eventId = 0;
    Level level = Level::Unset;
    std::int64_t timeUnixMs = 0;  // TimeCreated/@SystemTime, UTC.
    std::uint64_t recordId = 0;
    // EventData/Data (by Name, or "param1".."paramN" when unnamed) and the leaf elements of
    // UserData, in document order.
    std::vector<std::pair<std::wstring, std::wstring>> data;
    // Rendered message text when the publisher's message table was available; else empty.
    std::wstring message;

    const std::wstring* get(std::wstring_view name) const;
};

// Parses "2026-12-01T10:22:05.1234567Z" (any fraction length, 'Z' required) to UTC
// milliseconds. Returns nullopt for anything else.
std::optional<std::int64_t> parseIsoUtc(std::wstring_view s);

// Decodes one rendered event. Fails if the XML is malformed or has no provider / event id /
// timestamp, since such a record cannot be classified or dated honestly.
Result<EventRecord> parseEventXml(std::wstring_view xml);

}  // namespace pchc::events
