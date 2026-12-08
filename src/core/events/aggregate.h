// Turns classified events into incidents and per-signal counts.
//
// One crash leaves several records behind: a bug check logs BugCheck 1001 and Kernel-Power 41
// on the next boot, and EventLog 6008 usually follows. Records of the same reboot (within
// kSameIncidentMs of each other) are merged into one incident so nothing is counted twice:
//   - each Kernel-Power 41 joins the nearest unclaimed BugCheck 1001 in range;
//   - each EventLog 6008 joins the nearest bug check / Kernel-Power 41 incident in range
//     that has no 6008 yet;
//   - two 1001s or two 41s are never merged (each one is a separate boot).
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "core/events/classify.h"

namespace pchc::events {

inline constexpr std::int64_t kSameIncidentMs = 15 * 60 * 1000;
inline constexpr std::int64_t kDayMs = 24 * 60 * 60 * 1000;

struct Incident {
    ClassifiedEvent event;  // The most informative record (1001 over 41 over 6008).
    std::vector<std::wstring> alsoLogged;  // "Kernel-Power 41", "EventLog 6008" when merged.
};

struct SignalStats {
    int recent = 0;  // Incidents in the short window (30 days).
    int total = 0;   // Incidents in the long window (90 days).
    std::optional<std::int64_t> firstSeen, lastSeen;  // Over the long window.
};

struct Aggregate {
    std::vector<Incident> incidents;  // Within the long window, newest first.
    std::array<SignalStats, kSignalCount> stats{};
    std::vector<std::uint32_t> bugcheckCodes;  // Distinct stop codes in the long window, most frequent first.

    const SignalStats& of(Signal s) const { return stats[static_cast<std::size_t>(s)]; }
};

// `nowMs` anchors the windows; events dated after it (clock changes) still count as recent.
Aggregate aggregate(std::vector<ClassifiedEvent> events, std::int64_t nowMs, int recentDays = 30, int totalDays = 90);

}  // namespace pchc::events
