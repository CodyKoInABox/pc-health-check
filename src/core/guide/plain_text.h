// Everyday wording for findings, for the Health summary and the exports. The detailed pages keep
// the rules' own titles and explanations; this only adds a short headline a non-technical user
// can read ("The PC switched off without shutting down properly") and one sentence on why it
// matters. Nothing here judges anything: the status always comes from the finding.
#pragma once

#include <optional>
#include <string_view>

#include "core/model.h"

namespace pchc::guide {

struct PlainText {
    std::wstring_view headline;  // What kind of issue it is, without numbers ("A drive is almost full").
    std::wstring_view why;       // One sentence: why it matters to the user.
};

// The wording for a rule id; nullopt for ids without an entry (the finding's title is used then).
std::optional<PlainText> plainTextFor(std::wstring_view ruleId);

// Status words shown on the guide pages and in the legend: "Problem", "Possible problem",
// "Couldn't check", "Good", "Note".
std::wstring_view statusWord(Status s);
// One sentence per status word, for the "What do the status words mean?" legend.
std::wstring_view statusMeaning(Status s);

}  // namespace pchc::guide
