// What a report property means for a comparison: which group it belongs to, which direction is
// worse, how big a change has to be to matter, and whether a per-month rate makes sense for it.
// Properties without an entry still compare (numbers neutral, text and flags as settings), so a
// new collector shows up in a comparison without touching this table.
#pragma once

#include <string>
#include <string_view>

namespace pchc::compare {

// Display order of the groups in a comparison.
enum class Group {
    NewProblems,    // Findings that appeared or got worse.
    Resolved,       // Findings that are gone or got better.
    Hardware,       // Added, removed or changed hardware.
    Wear,           // SSD and battery wear.
    Errors,         // Error counters and event counts.
    Temperature,
    Space,          // Free space.
    Software,       // OS build, BIOS, driver and firmware versions.
    Usage,          // Hours, cycles and data written: they only say how much the PC was used.
    Settings,       // Everything else that is text or a flag.
    OtherFindings,  // Findings that appeared or went away without being a problem.
    Other,          // Other numbers that changed.
    Live,           // Readings that differ on every run (load, clocks, uptime, charge level).
    Coverage,       // Facts that exist in only one report, or became readable or unreadable.
};
inline constexpr int kGroupCount = 14;

enum class Trend { Neutral, HigherIsWorse, LowerIsWorse };

// How a lifetime estimate would be derived from the value, if one is allowed at all.
enum class Lifetime { None, UsedPercent, RemainingPercent };

struct MetricPolicy {
    std::wstring_view key;
    std::wstring_view label;
    Group group;
    Trend trend = Trend::Neutral;
    double notableDelta = 0;   // Smaller changes are shown but not highlighted. 0: any change counts.
    bool monotonic = false;    // Cumulative counter: a decrease means a different drive or a reset.
    bool hours = false;        // Power-on hours: must fit in the time between the reports.
    bool windowed = false;     // Count inside the event window: comparable only for equal windows.
    int rateAfterDays = 0;     // Per-month rate shown when the reports are at least this far apart; 0: never.
    Lifetime lifetime = Lifetime::None;
    bool hidden = false;       // Duplicates another property; never listed.
};

// Never null: unknown keys get a neutral policy in `Group::Other` (see `defaultGroupFor`).
const MetricPolicy* findPolicy(std::wstring_view key);

// Group for a property without policy: text and flags are settings, numbers are "other".
Group defaultGroup(bool numeric);

// Human label: the policy's, then the area label tables, then the key itself made readable.
std::wstring labelFor(std::wstring_view key);

const wchar_t* groupTitle(Group g);

}  // namespace pchc::compare
