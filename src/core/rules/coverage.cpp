#include "core/rules/coverage.h"

namespace pchc::rules {
namespace {

constexpr RuleInfo kRules[] = {
    {L"coverage.collector", Category::System, L"A check did not complete",
     L"collector runs (outcome and message)", L"Skipped, failed, cancelled or partial = could not verify",
     L"The diagnosis runner's own bookkeeping"},
};

bool startsWith(std::wstring_view s, std::wstring_view prefix) { return s.substr(0, prefix.size()) == prefix; }

}  // namespace

std::span<const RuleInfo> coverageRules() { return kRules; }

Category categoryForCollectorId(std::wstring_view id) {
    struct Entry {
        std::wstring_view prefix;
        Category category;
    };
    static constexpr Entry kMap[] = {
        {L"system.", Category::System},        {L"cpu.", Category::Processor},   {L"memory.", Category::Memory},
        {L"storage.", Category::Storage},      {L"gpu.", Category::Graphics},    {L"battery.", Category::Battery},
        {L"thermal.", Category::Thermal},      {L"events.", Category::Stability}, {L"stability.", Category::Stability},
        {L"devices.", Category::Configuration},    {L"os.", Category::OsIntegrity},  {L"security.", Category::Security},
        {L"config.", Category::Configuration}, {L"perf.", Category::Performance},
    };
    for (const Entry& e : kMap)
        if (startsWith(id, e.prefix)) return e.category;
    return Category::System;
}

void evaluateCoverage(const Report& report, std::vector<Finding>& out) {
    for (const CollectorRun& run : report.runs) {
        const wchar_t* what = nullptr;
        switch (run.outcome) {
            case RunOutcome::Completed: continue;
            case RunOutcome::Partial: what = L"ran only in part"; break;
            case RunOutcome::Skipped:
                if (startsWith(run.id, L"active.")) continue;
                what = L"was skipped";
                break;
            case RunOutcome::Failed: what = L"failed"; break;
            case RunOutcome::Cancelled: what = L"was cancelled"; break;
        }
        Finding f;
        f.ruleId = kRules[0].id;
        f.category = categoryForCollectorId(run.id);
        f.status = Status::Unavailable;
        f.subject = run.name;
        f.title = run.name + L" " + what;
        f.explanation = L"Nothing is claimed about what this check covers. " +
                        (run.message.empty() ? std::wstring(L"No reason was given.") : run.message);
        f.evidence.push_back({L"Diagnosis runner", run.id + L": " + std::wstring(toString(run.outcome))});
        out.push_back(std::move(f));
    }
}

}  // namespace pchc::rules
