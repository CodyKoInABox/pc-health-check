// "What you can do": manual tips picked by a fixed table from the findings of a report.
//
// A tip is shown only when a finding it lists is in the report with one of the statuses it lists;
// its "why" quotes those findings. The app never applies a tip: every step is for the user to do.
// See docs/RECOMMENDATIONS.md.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/guide/sheet.h"
#include "core/model.h"

namespace pchc::guide {

enum class Difficulty : std::uint8_t { Easy, Moderate, Advanced };
std::wstring_view difficultyWord(Difficulty d);  // "Easy", "Moderate", "Advanced (some risk)"

// Statuses a trigger accepts, as a bit mask.
enum StatusMask : std::uint8_t {
    kOnInfo = 1,
    kOnUnavailable = 2,
    kOnPossible = 4,
    kOnConfirmed = 8,
    kOnProblems = kOnPossible | kOnConfirmed,
};

// A rule id and the statuses that trigger the tip. The rule id kNeedsAdminRule stands for any
// unavailable finding that needs administrator rights, in a report taken without them.
struct Trigger {
    std::wstring_view ruleId;
    std::uint8_t statuses = kOnProblems;
};
inline constexpr std::wstring_view kNeedsAdminRule = L"*needs-administrator";

struct TipRule {
    std::wstring_view id;
    std::vector<Trigger> triggers;
    std::vector<std::wstring_view> context;  // Rule ids quoted as background (never trigger the tip).
    Difficulty difficulty = Difficulty::Easy;
    std::wstring_view title;
    std::wstring_view lead;  // Why it matters, one or two sentences.
    std::vector<std::wstring_view> steps;
    std::wstring_view benefit;  // Qualitative only: no invented numbers.
};

// The table, most important first (the order breaks ties between tips of the same status).
const std::vector<TipRule>& tipRules();

// Rule ids that deliberately have no tip, with the reason (tests check every rule is either here or in a trigger).
struct NoTip {
    std::wstring_view ruleId, reason;
};
const std::vector<NoTip>& rulesWithoutTip();

struct Tip {
    std::wstring id, title, lead, benefit;
    Difficulty difficulty = Difficulty::Easy;
    std::vector<std::wstring> evidence;  // "Memory speed: Memory runs at 2400 MT/s; ..." one per finding.
    std::vector<std::wstring> steps;
    std::vector<std::size_t> findings;   // Triggering findings (indexes into Report::findings).
    Status worst = Status::Info;         // The most serious triggering status.
};

inline constexpr std::size_t kMaxTipEvidence = 5;

// Tips for the report: problems first, then possible problems, then the rest; table order within.
std::vector<Tip> recommendations(const Report& report);

// The "why" paragraph: the lead, then the evidence lines (at most kMaxTipEvidence, then "and N more").
std::wstring tipWhy(const Tip& tip);
// Full details pane text: why, numbered steps, benefit, difficulty and risk.
std::wstring describeTip(const Tip& tip);

// The "What you can do" page.
Sheet tipsSheet(const Report& report, const std::vector<Tip>& tips);

}  // namespace pchc::guide
