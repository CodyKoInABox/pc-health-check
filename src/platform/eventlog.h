// Read-only event log access through the Windows Event Log API (wevtapi: EvtQuery, EvtNext,
// EvtRender, EvtFormatMessage). Nothing here can clear, export or write to a log.
#pragma once

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <string>

#include "core/events/event_record.h"
#include "core/result.h"

namespace pchc::platform {

struct EventReadOptions {
    std::size_t maxRecords = 5000;      // Newest first; the rest is reported as capped.
    std::uint32_t batchTimeoutMs = 10000;  // Per EvtNext call.
    bool formatMessages = true;            // Render the publisher's message text (first line kept).
    bool oldestFirst = false;              // Read from the oldest record instead of the newest.
    const std::atomic<bool>* cancel = nullptr;
};

struct EventReadResult {
    std::vector<events::EventRecord> records;  // Newest first.
    bool capped = false;         // More matching records existed than maxRecords.
    std::size_t unparsed = 0;    // Records whose XML could not be decoded (skipped, counted).
};

// Runs a structured XPath query against one channel, e.g. (L"System", L"*[System[...]]").
// Failures (log missing, access denied, invalid query) come back with the system's reason.
Result<EventReadResult> readEvents(const wchar_t* channel, const std::wstring& xpath,
                                   const EventReadOptions& options = {});

// Time of the oldest record still in a channel: where its retention window begins.
Result<std::int64_t> oldestEventUnixMs(const wchar_t* channel);

}  // namespace pchc::platform
