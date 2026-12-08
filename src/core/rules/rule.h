// Shared pieces for writing rules: rule metadata and finding builders.
//
// A rule is a pure function from facts to findings. It never reads the clock, the
// registry, the disk or anything else outside the `Report` it is given.
#pragma once

#include <span>
#include <string>
#include <vector>

#include "core/model.h"
#include "core/rules/facts.h"

namespace pchc::rules {

// Static description of one rule. Feeds `docs/RULES.md` and lets tests check that every
// finding a rule emits uses a documented id.
struct RuleInfo {
    const wchar_t* id;          // Stable, e.g. L"storage.nvme.percentage-used".
    Category category;
    const wchar_t* title;       // What the rule checks, as a short noun phrase.
    const wchar_t* inputs;      // Fact keys it reads.
    const wchar_t* thresholds;  // Plain-language decision rule, or L"-".
    const wchar_t* source;      // Where the limit or logic comes from (see thresholds.h).
};

// Locale-independent number for titles and explanations.
std::wstring num(double v);

struct FindingParts {
    Status status = Status::Info;
    std::wstring title;
    std::wstring explanation;
    std::wstring recommendation;  // Empty when there is nothing to do.
    TagSet tags;
    std::vector<Evidence> evidence;
};

// Finding for `component` under `rule`. Subject is the component's display name.
Finding makeFinding(const RuleInfo& rule, const Component& component, FindingParts parts);

// "Could not verify" finding for a fact the collector marked unavailable. The reason is the
// collector's own wording, shown verbatim.
Finding unavailableFinding(const RuleInfo& rule, const Component& component, const std::wstring& what,
                           const std::wstring& reason, const Property* property);

// Finds `id` in a family's rule table. Ids are literals checked by the tests.
const RuleInfo& lookup(std::span<const RuleInfo> table, std::wstring_view id);

// If `fact` is unavailable, appends the 'could not verify' finding and returns true, so a
// rule can `if (noteUnavailable(...)) return;` and otherwise go on to judge the value.
template <class T>
bool noteUnavailable(const Fact<T>& fact, const RuleInfo& rule, const Component& component, const wchar_t* what,
                     std::vector<Finding>& out) {
    if (!fact.unavailable()) return false;
    out.push_back(unavailableFinding(rule, component, what, fact.reason, fact.property));
    return true;
}

// Evidence list from the properties that a decision was based on (null entries skipped).
std::vector<Evidence> evidenceFrom(std::initializer_list<const Property*> properties);

}  // namespace pchc::rules
