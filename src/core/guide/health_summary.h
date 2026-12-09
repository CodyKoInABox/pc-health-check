// The Health summary page: how the PC is doing, in everyday words, built only from findings.
//
// There is no score. The verdict is one of five words picked by a fixed rule from the statuses
// of the findings (see verdictFor and docs/HEALTH.md), and every line below it points back to the
// findings it restates.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/dashboard/dashboard.h"
#include "core/model.h"

namespace pchc::guide {

enum class Verdict : std::uint8_t {
    NotChecked,      // No findings at all (nothing ran yet).
    NeedsAttention,  // At least one confirmed problem.
    WorthALook,      // No confirmed problem, at least one possible problem.
    LooksHealthy,    // No problems, and at least one check came back good.
    CouldNotTell,    // No problems, but nothing came back good either (only "couldn't check" and notes).
};

// What the verdict is decided from. Problems and things worth checking count issues (findings of
// the same kind grouped, as listed under Top issues); the others count findings.
struct VerdictCounts {
    std::size_t problems = 0;      // Confirmed issues.
    std::size_t worthChecking = 0; // Possible issues.
    std::size_t couldntCheck = 0;  // Unavailable findings.
    std::size_t good = 0;          // Ok findings.
};

Verdict verdictFor(const VerdictCounts& c);
std::wstring_view verdictWord(Verdict v);  // "Needs attention", "Worth a look", ...
Status verdictStatus(Verdict v);           // The icon: Confirmed (red), Possible (yellow), Ok (green), Unavailable (grey).
// "Needs attention: 1 problem and 7 things worth checking. 6 things couldn't be checked."
std::wstring verdictSentence(Verdict v, const VerdictCounts& c);

// Findings of one rule with the same status, grouped into one line.
struct Issue {
    Status status = Status::Possible;
    std::wstring ruleId;
    std::wstring headline;               // Everyday words (plain_text.h), or the finding's title.
    std::wstring why;                    // One sentence, or the finding's explanation.
    std::vector<std::wstring> subjects;  // What it is about, one per finding.
    std::vector<std::size_t> findings;   // Indexes into Report::findings.
    dashboard::Target target = dashboard::Target::Findings;
};

struct HealthyPart {
    std::wstring item, value;  // From the Overview page row ("Processor", "Intel Core i9-9900K ...").
    dashboard::Target target = dashboard::Target::System;
};

struct Unchecked {
    std::wstring what;    // "Disk 2: Drive health (SMART): could not be verified"
    std::wstring how;     // What would make it checkable, or why nothing can be done.
    std::wstring reason;  // The collector's reason, verbatim.
    bool needsAdmin = false;
    std::size_t finding = 0;
    dashboard::Target target = dashboard::Target::Findings;
};

// How the results on screen were obtained; the window knows, a report file does not.
struct RunContext {
    bool saved = false;
    std::wstring fileName;  // Saved report file name, when saved.
    bool known = true;      // False in exports, where live vs saved is not stated.
};

struct HealthSummary {
    Verdict verdict = Verdict::NotChecked;
    VerdictCounts counts;
    std::wstring sentence;
    std::wstring context;              // "Checked 2026-12-08 23:40:06 UTC as a standard user · live results"
    std::vector<Issue> issues;         // Most important first: problems, then possible problems.
    std::size_t moreIssues = 0;        // Issues left out of `issues` (shown on All findings).
    std::vector<HealthyPart> healthy;  // Overview parts whose status is Good.
    std::vector<Unchecked> unchecked;
};

inline constexpr std::size_t kMaxTopIssues = 10;

HealthSummary buildHealthSummary(const Report& report, const RunContext& context = {});

// An unavailable finding whose reason says it needs administrator rights.
bool needsAdministrator(const Finding& f);

// The page a finding's details live on (by rule id family, then category).
dashboard::Target targetFor(const Finding& f);

// Details pane text for an issue: the plain words, then each finding's own title and explanation.
std::wstring describeIssue(const Report& report, const Issue& issue);

// The status word legend, one line per word.
std::wstring statusLegend();

}  // namespace pchc::guide
