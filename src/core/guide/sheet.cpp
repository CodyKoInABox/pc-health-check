#include "core/guide/sheet.h"

#include <algorithm>

#include "core/guide/plain_text.h"

namespace pchc::guide {
namespace {

constexpr wchar_t kVerdictRule[] =
    L"How the verdict is chosen (no score is computed):\r\n"
    L"\u2022 Needs attention: at least one problem.\r\n"
    L"\u2022 Worth a look: no problem, but at least one possible problem.\r\n"
    L"\u2022 Looks healthy: no problem or possible problem, and at least one check came back good.\r\n"
    L"\u2022 Couldn't tell: nothing came back good or bad.\r\n"
    L"\u2022 Not checked yet: no diagnosis has run.\r\n";

std::wstring openHint(dashboard::Target t) {
    return L"\r\n\r\nDouble-click or press Enter to open the " + std::wstring(dashboard::targetName(t)) + L" page.";
}

}  // namespace

std::wstring shortList(const std::vector<std::wstring>& items, std::size_t show) {
    std::wstring out;
    const std::size_t n = std::min(items.size(), show);
    for (std::size_t i = 0; i < n; ++i) out += (i ? L", " : L"") + items[i];
    if (items.size() > n) out += L" and " + std::to_wstring(items.size() - n) + L" more";
    return out;
}

Sheet healthSheet(const Report& report, const HealthSummary& h) {
    Sheet sheet;
    // The verdict and the run context first: the list columns cut long lines off in the default window.
    const std::wstring how = L"Select a line to see what it means and the evidence behind it. Double-click it (or press Enter) to open "
                             L"the page with the full details.";
    sheet.hint = h.verdict == Verdict::NotChecked ? how : h.sentence + L"\r\n" + h.context + L"\r\n\r\n" + how;

    SheetSection top{L"How this PC is doing", std::wstring(kVerdictRule), {}};
    top.rows.push_back({std::wstring(verdictWord(h.verdict)), h.sentence, L"", verdictStatus(h.verdict),
                        h.sentence + L"\r\n\r\n" + kVerdictRule + L"\r\n" + statusLegend(), std::nullopt});
    if (h.verdict != Verdict::NotChecked)
        top.rows.push_back({L"Checked", h.context, L"", std::nullopt,
                            h.context + L"\r\n\r\nResults describe the PC at the moment of the check.", dashboard::Target::Log});
    sheet.sections.push_back(std::move(top));
    if (h.verdict == Verdict::NotChecked) return sheet;

    SheetSection issues{L"Top issues", L"The most important problems first, then possible problems. Findings of the same kind are one line.", {}};
    for (const Issue& is : h.issues) {
        const std::wstring about = shortList(is.subjects);
        issues.rows.push_back({is.headline, about.empty() ? is.why : about + L" \u2014 " + is.why, std::wstring(statusWord(is.status)),
                               is.status, describeIssue(report, is), is.target});
    }
    if (h.moreIssues > 0)
        issues.rows.push_back({L"And " + std::to_wstring(h.moreIssues) + L" more", L"Listed on the All findings page.", L"",
                               std::nullopt, L"The other issues are on the All findings page.", dashboard::Target::Findings});
    if (h.issues.empty())
        issues.rows.push_back({L"No problems found", L"Nothing came back as a problem or a possible problem.", L"", Status::Ok,
                               L"No finding has the status Problem or Possible problem.", std::nullopt});
    sheet.sections.push_back(std::move(issues));

    SheetSection healthy{L"What's healthy", L"Parts on the Overview page that were checked and came back Good.", {}};
    for (const HealthyPart& p : h.healthy)
        healthy.rows.push_back({p.item, p.value, std::wstring(statusWord(Status::Ok)), Status::Ok,
                                p.item + L": " + p.value + L"\r\n\r\nChecked, and nothing wrong was found for this part." + openHint(p.target),
                                p.target});
    if (healthy.rows.empty())
        healthy.rows.push_back({L"Nothing to list", L"No part came back Good in this check.", L"", std::nullopt, L"", std::nullopt});
    sheet.sections.push_back(std::move(healthy));

    if (!h.unchecked.empty()) {
        SheetSection gaps{L"Couldn't check", L"Checks that could not read their data, and what would make them readable. Nothing is claimed about them.", {}};
        for (const Unchecked& u : h.unchecked)
            gaps.rows.push_back({u.what, u.how, std::wstring(statusWord(Status::Unavailable)), Status::Unavailable,
                                 u.what + L"\r\n\r\nWhy: " + u.reason + L"\r\n\r\nWhat you can do: " + u.how + openHint(u.target),
                                 u.target});
        sheet.sections.push_back(std::move(gaps));
    }

    SheetSection legend{L"What the status words mean", statusLegend(), {}};
    for (Status s : {Status::Confirmed, Status::Possible, Status::Unavailable, Status::Ok, Status::Info}) {
        std::wstring meaning(statusMeaning(s));
        const auto colon = meaning.find(L": ");
        legend.rows.push_back({std::wstring(statusWord(s)), colon == std::wstring::npos ? meaning : meaning.substr(colon + 2), L"", s,
                               meaning, std::nullopt});
    }
    sheet.sections.push_back(std::move(legend));
    return sheet;
}

}  // namespace pchc::guide
