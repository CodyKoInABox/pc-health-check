// Power-on history rebuilt from the System event log: when Windows started, resumed, slept and
// shut down, and how long it was awake in between. Pure (no Windows headers), so the timeline
// logic is unit-tested on synthetic and real event sequences. See docs/LIFETIME.md.
//
// The log only covers its retention window, and a session that ended in a crash or power loss
// has no recorded end. Such sessions are counted but their time is left out, so every total
// here is a lower bound for the window it names, never an extrapolation.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/events/classify.h"
#include "core/events/event_record.h"

namespace pchc::lifetime {

enum class MarkerKind : std::uint8_t {
    Start,  // Windows started or resumed (Kernel-General 12, EventLog 6005, Kernel-Boot 27, Kernel-Power 107, Power-Troubleshooter 1).
    Stop,   // Windows shut down or went to sleep/hibernation (Kernel-General 13, EventLog 6006, Kernel-Power 42 / 109, User32 1074).
    Crash,  // The previous session ended without a clean shutdown (Kernel-Power 41, EventLog 6008).
};

// What a start marker says about the start it belongs to.
enum class StartHint : std::uint8_t {
    None,         // Says nothing on its own (Kernel-Power 107, Power-Troubleshooter 1).
    ColdBoot,     // Kernel-General 12, EventLog 6005, Kernel-Boot 27 with BootType 0.
    FastStartup,  // Kernel-Boot 27 with BootType 1 (hybrid boot).
    Hibernate,    // Kernel-Boot 27 with BootType 2 (resume from hibernation).
};

struct PowerMarker {
    std::int64_t timeUnixMs = 0;
    MarkerKind kind = MarkerKind::Start;
    StartHint hint = StartHint::None;
};

// The event log queries that return every marker (System log, all of its retention window).
std::vector<events::EventQuery> powerHistoryQueries();

// Maps one System log record to a marker; nullopt for anything else.
std::optional<PowerMarker> classifyPowerEvent(const events::EventRecord& r);

// Power-Troubleshooter 1 (logged at every wake) also records when the PC went to sleep
// (SleepTime). Kernel-Power 42 is the other record of that moment but is not always present, and a
// resume with no recorded sleep leaves the session before it with an unknown end. Returns a Stop
// marker at SleepTime, or nullopt for any other event or an unreadable / implausible time.
std::optional<PowerMarker> sleepStartFromWake(const events::EventRecord& r);

// Every marker one record gives: its own (classifyPowerEvent) and, for a wake event, the sleep's start.
void appendPowerMarkers(const events::EventRecord& r, std::vector<PowerMarker>& out);

// Adds one record to the counts under "<provider without Microsoft-Windows-> <event id>"; a
// Power-Troubleshooter 1 whose SleepTime is usable is also counted as "... (usable SleepTime)".
void tallyPowerEvent(const events::EventRecord& r, std::vector<std::pair<std::wstring, std::size_t>>& counts);

enum class StartKind : std::uint8_t { ColdBoot, FastStartup, Resume };

struct AwakeSession {
    std::int64_t startUnixMs = 0;
    std::int64_t endUnixMs = 0;
    bool startsAtWindow = false;  // Already running when the log begins: counted from the window start.
    bool ongoing = false;         // The current session: counted up to "now".
    StartKind kind = StartKind::ColdBoot;
};

struct PowerHistory {
    std::int64_t windowStartUnixMs = 0;  // Oldest record of the System log (or of the markers, when capped).
    std::int64_t nowUnixMs = 0;
    bool capped = false;                 // More markers existed than were read: the window was shortened.
    std::size_t coldBoots = 0;
    std::size_t fastStartupBoots = 0;
    std::size_t resumes = 0;             // From sleep or hibernation.
    std::size_t unknownEnds = 0;         // Starts that follow a start with no stop between: a crash, power loss or reset, or a sleep the log does not mark.
    std::size_t unknownEndsShort = 0;    // Of those, the next start came within kShortSessionMs of the session's start.
    std::int64_t unknownEndMedianMs = 0;  // Median time from such a start to the next start.
    std::int64_t unknownEndSpanMs = 0;    // Their total: the most awake time the log could be hiding there.
    std::size_t stopsWhileOff = 0;       // Stops that follow a stop with no start between.
    std::size_t crashMarkers = 0;        // Kernel-Power 41 / EventLog 6008 groups seen.
    std::int64_t awakeMs = 0;            // Sum of the sessions below.
    std::optional<std::int64_t> lastPowerOnUnixMs;  // Newest cold or Fast Startup boot.
    std::optional<StartKind> lastPowerOnKind;
    std::vector<AwakeSession> sessions;  // Oldest first; only sessions with a known start and end.
    // How many records of each kind the log held ("Kernel-Power 107", ...), filled by the collector
    // with tallyPowerEvent. Diagnostic: it shows which events the totals above were built from.
    std::vector<std::pair<std::wstring, std::size_t>> eventCounts;

    std::size_t boots() const { return coldBoots + fastStartupBoots; }
};

// Markers that close together (within this gap) and of the same kind describe one transition:
// a boot logs Kernel-General 12, Kernel-Boot 27 and EventLog 6005 within seconds of each other.
inline constexpr std::int64_t kMarkerGroupGapMs = 5 * 60 * 1000;

// A start followed by another start this soon, with no recorded stop between them, is counted
// in PowerHistory::unknownEndsShort: it says how many "unknown ends" are not hours-long sessions.
inline constexpr std::int64_t kShortSessionMs = 10 * 60 * 1000;

// Builds the timeline. `markers` may be in any order. `windowStartUnixMs` is the oldest record
// in the System log; markers older than that (clock changes) are ignored.
PowerHistory buildPowerHistory(std::vector<PowerMarker> markers, std::int64_t windowStartUnixMs, std::int64_t nowUnixMs,
                               bool capped);

// Awake time inside [fromUnixMs, now], clipping sessions that straddle `fromUnixMs`.
std::int64_t awakeMsSince(const PowerHistory& h, std::int64_t fromUnixMs);

}  // namespace pchc::lifetime
