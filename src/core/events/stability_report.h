// Turns what the stability collector read (event logs, crash dumps, Reliability Monitor)
// into report components: one "events" component carrying the rule facts (see
// core/rules/facts.h), one component per incident and per dump file for the Stability tab
// and the exports. Pure, so every branch is unit-tested without Windows.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/events/classify.h"
#include "core/model.h"

namespace pchc::events {

inline constexpr int kRecentDays = 30;
inline constexpr int kHistoryDays = 90;
inline constexpr std::size_t kMaxListedIncidents = 300;  // Per report; counts are never capped.
inline constexpr std::size_t kRecentEvidence = 5;        // Newest records quoted per count.

// Component ids / prefixes used by the UI to find the stability data.
inline constexpr const wchar_t* kEventsComponentId = L"events";
inline constexpr const wchar_t* kIncidentIdPrefix = L"events/incident/";
inline constexpr const wchar_t* kDumpsComponentId = L"dumps";
inline constexpr const wchar_t* kDumpFileIdPrefix = L"dumps/file/";

struct LogScan {
    std::wstring channel;               // "System" or "Application".
    std::optional<std::wstring> error;  // Set when the log could not be read.
    std::vector<ClassifiedEvent> events;
    bool capped = false;  // The reader stopped at its record limit; counts are a lower bound.
};

struct DumpFile {
    std::wstring path;
    std::int64_t modifiedUnixMs = 0;
    std::uint64_t sizeBytes = 0;
    std::optional<std::uint32_t> bugcheckCode;
    std::wstring headerNote;  // Why the code is missing (unreadable, incomplete...); may be empty.
};

struct DumpScan {
    std::wstring location;              // Folder or file that was looked at.
    std::optional<std::wstring> error;  // Set when it could not be read.
    std::vector<DumpFile> files;        // Empty when nothing is there.
};

struct ReliabilityReading {
    std::optional<std::wstring> error;
    double index = 0;
    std::int64_t timeUnixMs = 0;
};

struct StabilityInputs {
    std::int64_t nowMs = 0;
    std::vector<LogScan> logs;
    std::optional<DumpScan> minidumps;
    std::optional<DumpScan> memoryDump;
    std::optional<ReliabilityReading> reliability;
};

// Which log each signal comes from.
const wchar_t* channelOf(Signal s);
// Fact key (core/rules/facts.h) that counts each signal.
const wchar_t* factKeyOf(Signal s);

std::vector<Component> buildStabilityComponents(const StabilityInputs& in);

// "1.4 GB" / "700.3 KB"-style size of a dump file (one decimal, binary units).
std::wstring formatFileSize(std::uint64_t bytes);

}  // namespace pchc::events
