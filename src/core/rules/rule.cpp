#include "core/rules/rule.h"

namespace pchc::rules {

std::wstring num(double v) { return formatValue(Value{v}); }

Finding makeFinding(const RuleInfo& rule, const Component& component, FindingParts parts) {
    Finding f;
    f.ruleId = rule.id;
    f.category = rule.category;
    f.status = parts.status;
    f.tags = parts.tags;
    f.subject = component.name;
    f.title = std::move(parts.title);
    f.explanation = std::move(parts.explanation);
    f.recommendation = std::move(parts.recommendation);
    f.evidence = std::move(parts.evidence);
    return f;
}

Finding unavailableFinding(const RuleInfo& rule, const Component& component, const std::wstring& what,
                           const std::wstring& reason, const Property* property) {
    FindingParts parts;
    parts.status = Status::Unavailable;
    parts.title = what + L": could not be verified";
    parts.explanation = L"This check could not run, so nothing is claimed about it either way. Reason: " +
                        (reason.empty() ? std::wstring(L"not given by the data source") : reason) + L".";
    parts.evidence = evidenceFrom({property});
    return makeFinding(rule, component, std::move(parts));
}

const RuleInfo& lookup(std::span<const RuleInfo> table, std::wstring_view id) {
    for (const RuleInfo& r : table)
        if (id == r.id) return r;
    return table.front();  // Unreachable for literal ids; keeps the function total.
}

std::vector<Evidence> evidenceFrom(std::initializer_list<const Property*> properties) {
    std::vector<Evidence> out;
    for (const Property* p : properties)
        if (p) out.push_back(evidenceOf(*p));
    return out;
}

}  // namespace pchc::rules
