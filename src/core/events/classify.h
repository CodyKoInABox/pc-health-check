// Maps raw event records to the stability signals the rules reason about.
//
// Only a fixed, documented list of (provider, event id) pairs is recognised; everything else
// is ignored rather than guessed at. See docs/RULES.md "Event sources".
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/events/event_record.h"

namespace pchc::events {

enum class Signal : std::uint8_t {
    WheaFatal,           // WHEA-Logger, Critical/Error level: uncorrected hardware error.
    WheaCorrected,       // WHEA-Logger, Warning level: corrected hardware error.
    BugCheck,            // BugCheck 1001, or Kernel-Power 41 with a non-zero BugcheckCode.
    UnexpectedShutdown,  // Kernel-Power 41 without a bugcheck, EventLog 6008.
    DiskError,           // disk / storage miniport errors, retries and resets.
    FsCorruption,        // Ntfs 55, Ntfs 98 at warning level or worse.
    GpuReset,            // Display 4101 (TDR: driver stopped responding and recovered).
    AppCrash,            // Application Error 1000.
    AppHang,             // Application Hang 1002.
};
inline constexpr int kSignalCount = 9;

std::wstring_view toString(Signal s);  // Short display name: "Bug check", "Disk error"...

// Where a record came from, for de-duplication (see aggregate.h).
enum class Origin : std::uint8_t { Other, BugCheck1001, KernelPower41, EventLog6008 };

struct ClassifiedEvent {
    Signal signal = Signal::AppCrash;
    Origin origin = Origin::Other;
    std::int64_t timeUnixMs = 0;
    std::wstring provider;
    std::uint32_t eventId = 0;
    Level level = Level::Unset;
    std::wstring summary;  // One line, written by us: what the record means.
    std::wstring detail;   // Device, application, error source...; may be empty.
    std::wstring message;  // First line of the publisher's rendered message; may be empty.
    std::optional<std::uint32_t> bugcheckCode;
};

std::optional<ClassifiedEvent> classify(const EventRecord& record);

// Event log queries (structured XPath for EvtQuery) that select every record `classify`
// recognises from the last `days` days. One small query per source keeps each expression
// far below the event log's XPath complexity limits; `classify` still makes the final call.
struct EventQuery {
    const wchar_t* channel;  // "System" or "Application".
    std::wstring xpath;
};
std::vector<EventQuery> eventQueries(int days);

// Bug check codes. The 0x10000000 "extended parameters" flag is folded into the base code.
std::uint32_t normalizeBugcheck(std::uint32_t code);
// Symbolic name of common stop codes ("DRIVER_POWER_STATE_FAILURE"); empty when unknown.
std::wstring_view bugcheckName(std::uint32_t code);
// "0x0000009F (DRIVER_POWER_STATE_FAILURE)" or "0x0000ABCD".
std::wstring formatBugcheck(std::uint32_t code);
// WHEA ErrorSource value to its WHEA_ERROR_SOURCE_TYPE name; empty when unknown.
std::wstring_view wheaErrorSourceName(std::uint64_t source);

}  // namespace pchc::events
