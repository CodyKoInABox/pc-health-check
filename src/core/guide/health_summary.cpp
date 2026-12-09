#include "core/guide/health_summary.h"

#include <algorithm>
#include <utility>

#include "core/format.h"
#include "core/guide/plain_text.h"
#include "core/text.h"

namespace pchc::guide {
namespace {

std::wstring counted(std::size_t n, std::wstring_view one, std::wstring_view many) {
    return std::to_wstring(n) + L" " + std::wstring(n == 1 ? one : many);
}

bool containsNoCase(std::wstring_view text, std::wstring_view what) {
    if (what.size() > text.size()) return false;
    for (std::size_t i = 0; i + what.size() <= text.size(); ++i)
        if (equalsNoCase(text.substr(i, what.size()), what)) return true;
    return false;
}

// Which issues come first when two have the same status: what risks data or stability before
// what costs performance or is a setting.
int categoryOrder(Category c) {
    switch (c) {
        case Category::Storage: return 0;
        case Category::Stability: return 1;
        case Category::Memory: return 2;
        case Category::Processor:
        case Category::Thermal: return 3;
        case Category::Graphics: return 4;
        case Category::OsIntegrity: return 5;
        case Category::Security: return 6;
        case Category::Performance: return 7;
        case Category::Configuration: return 8;
        case Category::Battery: return 9;
        case Category::System: return 10;
    }
    return 11;
}

// "Reason: ..." from an unavailable finding's explanation, or the whole explanation.
std::wstring reasonOf(const Finding& f) {
    constexpr std::wstring_view kReason = L"Reason: ";
    const auto at = f.explanation.find(kReason);
    return at == std::wstring::npos ? f.explanation : f.explanation.substr(at + kReason.size());
}

// What would make an unavailable check readable, for the checks that have a known answer.
std::wstring howToCheck(const Finding& f, const std::wstring& reason, bool needsAdmin, bool elevated) {
    if (needsAdmin)
        return elevated ? L"Even with administrator rights Windows did not provide it on this PC."
                        : L"Run as administrator: Tools > Restart as Administrator, then Start Diagnosis again.";
    constexpr std::wstring_view kNotApplicable = L"Not applicable: ";
    if (reason.starts_with(kNotApplicable)) return L"Nothing to do: " + reason.substr(kNotApplicable.size());
    if (f.ruleId == L"cpu.temperature")
        return L"Reading it needs a kernel driver, which this program never installs. The motherboard maker's monitoring "
               L"tool can show it.";
    if (f.ruleId == L"memory.diagnostic-errors")
        return L"Run Windows Memory Diagnostic (Start menu > Windows Memory Diagnostic) if you suspect the memory; the next "
               L"check reads its result.";
    if (f.ruleId == L"os.component-store")
        return L"Optional: in an administrator Command Prompt run DISM /Online /Cleanup-Image /ScanHealth; the next check "
               L"reads its result.";
    if (f.ruleId == L"coverage.collector") return L"Part of this check had no data on this PC; the Scan log page says which.";
    return L"Windows did not provide this on this PC, so nothing is claimed either way.";
}

}  // namespace

Verdict verdictFor(const VerdictCounts& c) {
    if (c.problems > 0) return Verdict::NeedsAttention;
    if (c.worthChecking > 0) return Verdict::WorthALook;
    if (c.good > 0) return Verdict::LooksHealthy;
    if (c.couldntCheck > 0) return Verdict::CouldNotTell;
    return Verdict::NotChecked;
}

std::wstring_view verdictWord(Verdict v) {
    switch (v) {
        case Verdict::NotChecked: return L"Not checked yet";
        case Verdict::NeedsAttention: return L"Needs attention";
        case Verdict::WorthALook: return L"Worth a look";
        case Verdict::LooksHealthy: return L"Looks healthy";
        case Verdict::CouldNotTell: return L"Couldn't tell";
    }
    return L"";
}

Status verdictStatus(Verdict v) {
    switch (v) {
        case Verdict::NeedsAttention: return Status::Confirmed;
        case Verdict::WorthALook: return Status::Possible;
        case Verdict::LooksHealthy: return Status::Ok;
        case Verdict::NotChecked:
        case Verdict::CouldNotTell: return Status::Unavailable;
    }
    return Status::Unavailable;
}

std::wstring verdictSentence(Verdict v, const VerdictCounts& c) {
    std::wstring s = std::wstring(verdictWord(v)) + L": ";
    switch (v) {
        case Verdict::NotChecked: return s + L"start a diagnosis (F5) to see how this PC is doing.";
        case Verdict::NeedsAttention:
            s += counted(c.problems, L"problem", L"problems");
            if (c.worthChecking > 0) s += L" and " + counted(c.worthChecking, L"thing", L"things") + L" worth checking";
            s += L".";
            break;
        case Verdict::WorthALook:
            s += L"no problems found, but " + counted(c.worthChecking, L"thing is", L"things are") + L" worth checking.";
            break;
        case Verdict::LooksHealthy: s += L"no problems found."; break;
        case Verdict::CouldNotTell: s += L"nothing came back good or bad."; break;
    }
    if (c.couldntCheck > 0) s += L" " + counted(c.couldntCheck, L"thing", L"things") + L" couldn't be checked.";
    return s;
}

bool needsAdministrator(const Finding& f) {
    return f.status == Status::Unavailable && containsNoCase(f.explanation, L"administrator");
}

dashboard::Target targetFor(const Finding& f) {
    using dashboard::Target;
    static constexpr std::pair<std::wstring_view, Target> kByPrefix[] = {
        {L"storage.", Target::Storage},    {L"active.disk", Target::Storage},    {L"stability.", Target::Stability},
        {L"memory.", Target::Memory},      {L"active.memory", Target::Memory},   {L"cpu.", Target::Processor},
        {L"active.cpu", Target::Processor}, {L"gpu.", Target::Graphics},         {L"network.", Target::Network},
        {L"devices.", Target::Devices},    {L"services.", Target::Services},     {L"os.", Target::OsSecurity},
        {L"security.", Target::OsSecurity}, {L"config.", Target::Configuration}, {L"power.", Target::Power},
        {L"battery.", Target::Power},      {L"lifetime.", Target::Lifetime},     {L"coverage.", Target::Log},
        {L"system.", Target::System},
    };
    for (const auto& [prefix, target] : kByPrefix)
        if (f.ruleId.starts_with(prefix)) return target;
    switch (f.category) {
        case Category::Storage: return Target::Storage;
        case Category::Stability: return Target::Stability;
        case Category::Memory: return Target::Memory;
        case Category::Processor:
        case Category::Thermal: return Target::Processor;
        case Category::Graphics: return Target::Graphics;
        case Category::OsIntegrity:
        case Category::Security: return Target::OsSecurity;
        case Category::Configuration:
        case Category::Performance: return Target::Configuration;
        case Category::Battery: return Target::Power;
        case Category::System: return Target::System;
    }
    return Target::Findings;
}

HealthSummary buildHealthSummary(const Report& report, const RunContext& context) {
    HealthSummary h;
    const auto& findings = report.findings;

    // Issues: confirmed and possible findings, one line per (rule, status).
    std::vector<Issue> all;
    for (std::size_t i = 0; i < findings.size(); ++i) {
        const Finding& f = findings[i];
        if (f.status != Status::Confirmed && f.status != Status::Possible) continue;
        auto it = std::find_if(all.begin(), all.end(), [&](const Issue& is) { return is.ruleId == f.ruleId && is.status == f.status; });
        if (it == all.end()) {
            Issue is;
            is.status = f.status;
            is.ruleId = f.ruleId;
            if (const auto plain = plainTextFor(f.ruleId)) {
                is.headline = plain->headline;
                is.why = plain->why;
            } else {
                is.headline = f.title;
                is.why = f.explanation;
            }
            is.target = targetFor(f);
            all.push_back(std::move(is));
            it = all.end() - 1;
        }
        it->findings.push_back(i);
        if (!f.subject.empty() && std::find(it->subjects.begin(), it->subjects.end(), f.subject) == it->subjects.end())
            it->subjects.push_back(f.subject);
    }
    std::stable_sort(all.begin(), all.end(), [&](const Issue& a, const Issue& b) {
        if (severityRank(a.status) != severityRank(b.status)) return severityRank(a.status) > severityRank(b.status);
        return categoryOrder(findings[a.findings.front()].category) < categoryOrder(findings[b.findings.front()].category);
    });
    for (const Issue& is : all) (is.status == Status::Confirmed ? h.counts.problems : h.counts.worthChecking)++;
    if (all.size() > kMaxTopIssues) {
        h.moreIssues = all.size() - kMaxTopIssues;
        all.resize(kMaxTopIssues);
    }
    h.issues = std::move(all);

    // Couldn't check: every unavailable finding, with what would make it readable.
    for (std::size_t i = 0; i < findings.size(); ++i) {
        const Finding& f = findings[i];
        if (f.status == Status::Ok) ++h.counts.good;
        if (f.status != Status::Unavailable) continue;
        Unchecked u;
        u.what = !f.subject.empty() && f.title.find(f.subject) == std::wstring::npos ? f.subject + L": " + f.title : f.title;
        u.reason = reasonOf(f);
        u.needsAdmin = needsAdministrator(f);
        u.how = howToCheck(f, u.reason, u.needsAdmin, report.elevated);
        u.finding = i;
        u.target = targetFor(f);
        h.unchecked.push_back(std::move(u));
    }
    // Admin-only gaps first: they are the ones the user can close in one step.
    std::stable_sort(h.unchecked.begin(), h.unchecked.end(), [](const Unchecked& a, const Unchecked& b) { return a.needsAdmin > b.needsAdmin; });
    h.counts.couldntCheck = h.unchecked.size();

    // What's healthy: the Overview's parts that came back Good (only parts that were checked).
    const dashboard::Dashboard d = dashboard::buildDashboard(report);
    if (!d.sections.empty())
        for (const dashboard::Row& row : d.sections.front().rows)
            if (row.health.status == Status::Ok) {
                // "Good (1 not verified)": say that part of it could not be checked.
                std::wstring value = row.value;
                const std::wstring& word = row.health.word;
                if (const auto open = word.find(L'('); open != std::wstring::npos && word.back() == L')')
                    value += L" \u00B7 " + word.substr(open + 1, word.size() - open - 2);
                h.healthy.push_back({row.item, std::move(value), row.target});
            }

    h.verdict = verdictFor(h.counts);
    h.sentence = verdictSentence(h.verdict, h.counts);

    if (report.startedUnixMs > 0) h.context = L"Checked " + formatUtc(report.startedUnixMs);
    else h.context = L"Checked";
    h.context += report.elevated ? L" as administrator" : L" as a standard user (some checks need administrator)";
    if (context.known) h.context += context.saved ? L" \u00B7 saved report " + context.fileName : L" \u00B7 live results";
    return h;
}

std::wstring describeIssue(const Report& report, const Issue& issue) {
    std::wstring out = issue.headline + L"\r\n" + std::wstring(statusWord(issue.status)) + L". " + issue.why + L"\r\n";
    for (std::size_t i : issue.findings) {
        if (i >= report.findings.size()) continue;
        const Finding& f = report.findings[i];
        out += L"\r\n\u2022 " + (f.subject.empty() ? f.title : f.subject + L": " + f.title) + L"\r\n";
        if (!f.explanation.empty()) out += L"  " + f.explanation + L"\r\n";
        if (!f.recommendation.empty()) out += L"  What you can do: " + f.recommendation + L"\r\n";
    }
    out += L"\r\nThe What you can do page has step-by-step tips. Double-click or press Enter to open the " +
           std::wstring(dashboard::targetName(issue.target)) + L" page.";
    return out;
}

std::wstring statusLegend() {
    std::wstring out;
    for (Status s : {Status::Confirmed, Status::Possible, Status::Unavailable, Status::Ok, Status::Info})
        out += std::wstring(statusMeaning(s)) + L"\r\n";
    return out;
}

}  // namespace pchc::guide
