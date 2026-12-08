#include "core/summary.h"

#include <algorithm>
#include <iterator>

namespace pchc {
namespace {

struct SectionText {
    const wchar_t* title;
    const wchar_t* meaning;
};

constexpr SectionText kSectionText[kSectionCount] = {
    {L"Problems", L"Confirmed: the drive, Windows or the hardware itself reported it."},
    {L"Needs attention", L"Possible: the evidence suggests a problem but does not prove it."},
    {L"Wear", L"Everything that shows how worn parts are, healthy or not."},
    {L"Bottlenecks", L"Confirmed or possible issues that hold performance back or are settings worth changing, "
                     L"confirmed first. Not scored."},
    {L"Recommended actions", L"What the findings above suggest, once per distinct action. Nothing is done automatically."},
    {L"Could not verify", L"Checks that did not run or could not read their data. Nothing is claimed about them."},
    {L"Working fine", L"Checked, and the evidence says healthy."},
};

std::wstring itemText(const Finding& f) {
    if (f.subject.empty()) return f.title;
    return f.subject + L": " + f.title;
}

SummaryItem itemFor(std::size_t index, const Finding& f) {
    return {index, f.status, f.category, itemText(f)};
}

const wchar_t* tagLabel(Tag t) {
    switch (t) {
        case Tag::Wear: return L"shows wear";
        case Tag::Maintenance: return L"needs maintenance";
        case Tag::Bottleneck: return L"possible bottleneck";
        case Tag::Misconfiguration: return L"configuration";
        case Tag::Security: return L"security";
    }
    return L"";
}

std::wstring plural(std::size_t n, const wchar_t* one, const wchar_t* many) {
    return std::to_wstring(n) + L" " + (n == 1 ? one : many);
}

}  // namespace

bool isBottleneck(const Finding& f) {
    if (f.status != Status::Confirmed && f.status != Status::Possible) return false;
    return f.tags.has(Tag::Bottleneck) || (f.tags.has(Tag::Misconfiguration) && !f.tags.has(Tag::Security));
}

Summary buildSummary(const std::vector<Finding>& findings, std::optional<Category> only) {
    Summary s;
    for (std::size_t i = 0; i < kSectionCount; ++i)
        s.sections.push_back({static_cast<SectionId>(i), kSectionText[i].title, kSectionText[i].meaning, {}});
    const auto add = [&](SectionId id, SummaryItem item) {
        s.sections[static_cast<std::size_t>(id)].items.push_back(std::move(item));
    };

    for (std::size_t i = 0; i < findings.size(); ++i) {
        const Finding& f = findings[i];
        if (only && f.category != *only) continue;
        switch (f.status) {
            case Status::Confirmed: add(SectionId::Problems, itemFor(i, f)); break;
            case Status::Possible: add(SectionId::NeedsAttention, itemFor(i, f)); break;
            case Status::Unavailable: add(SectionId::CouldNotVerify, itemFor(i, f)); break;
            case Status::Ok: add(SectionId::WorkingFine, itemFor(i, f)); break;
            case Status::Info: break;  // Neutral facts: shown in the Findings tab, in no verdict section.
        }
        if (f.tags.has(Tag::Wear) && f.status != Status::Unavailable) add(SectionId::Wear, itemFor(i, f));
        if (isBottleneck(f)) add(SectionId::Bottlenecks, itemFor(i, f));
    }

    // Wear: most worrying first; the sort is stable so report order breaks ties.
    auto& wear = s.sections[static_cast<std::size_t>(SectionId::Wear)].items;
    std::stable_sort(wear.begin(), wear.end(), [](const SummaryItem& a, const SummaryItem& b) {
        return severityRank(a.status) > severityRank(b.status);
    });

    // Bottlenecks: confirmed before possible, report order otherwise.
    auto& slow = s.sections[static_cast<std::size_t>(SectionId::Bottlenecks)].items;
    std::stable_sort(slow.begin(), slow.end(), [](const SummaryItem& a, const SummaryItem& b) {
        return severityRank(a.status) > severityRank(b.status);
    });

    // Recommended actions: group findings that share the same recommendation text.
    struct Action {
        std::size_t first;
        Status worst;
        Category category;
        std::wstring text;
        std::vector<std::wstring> subjects;
    };
    std::vector<Action> actions;
    for (std::size_t i = 0; i < findings.size(); ++i) {
        const Finding& f = findings[i];
        if (only && f.category != *only) continue;
        if (f.recommendation.empty() || f.status == Status::Ok || f.status == Status::Unavailable) continue;
        auto it = std::find_if(actions.begin(), actions.end(), [&](const Action& a) { return a.text == f.recommendation; });
        if (it == actions.end()) {
            actions.push_back({i, f.status, f.category, f.recommendation, {}});
            it = std::prev(actions.end());
        }
        it->worst = worse(it->worst, f.status);
        if (!f.subject.empty() && std::find(it->subjects.begin(), it->subjects.end(), f.subject) == it->subjects.end())
            it->subjects.push_back(f.subject);
    }
    std::stable_sort(actions.begin(), actions.end(), [](const Action& a, const Action& b) {
        return severityRank(a.worst) > severityRank(b.worst);
    });
    for (const Action& a : actions) {
        std::wstring text = a.text;
        if (!a.subjects.empty()) {
            text += L" (";
            for (std::size_t k = 0; k < a.subjects.size(); ++k) text += (k ? L", " : L"") + a.subjects[k];
            text += L")";
        }
        add(SectionId::RecommendedActions, {a.first, a.worst, a.category, std::move(text)});
    }
    return s;
}

std::wstring categoryHeadline(const CategorySummary& c) {
    if (!c.checked()) return L"Not checked";
    std::wstring out;
    const auto part = [&](std::size_t n, const wchar_t* one, const wchar_t* many) {
        if (!n) return;
        if (!out.empty()) out += L" \u00B7 ";
        out += plural(n, one, many);
    };
    part(c.confirmed, L"problem", L"problems");
    part(c.possible, L"possible", L"possible");
    part(c.unavailable, L"not verified", L"not verified");
    if (c.ok) {
        if (!out.empty()) out += L" \u00B7 ";
        out += std::to_wstring(c.ok) + L" OK";
    }
    return out;
}

std::wstring describeFinding(const Finding& f) {
    const wchar_t* nl = L"\r\n";
    std::wstring out = f.title + nl;

    std::wstring line = f.subject.empty() ? std::wstring() : f.subject + L" \u00B7 ";
    line += std::wstring(toString(f.category)) + L" \u00B7 " + std::wstring(toString(f.status));
    for (Tag t : {Tag::Wear, Tag::Maintenance, Tag::Bottleneck, Tag::Misconfiguration, Tag::Security})
        if (f.tags.has(t)) line += std::wstring(L" \u00B7 ") + tagLabel(t);
    out += line + nl;

    if (!f.explanation.empty()) out += std::wstring(nl) + L"What it means" + nl + f.explanation + nl;
    if (!f.recommendation.empty()) out += std::wstring(nl) + L"What you can do" + nl + f.recommendation + nl;
    if (!f.evidence.empty()) {
        out += std::wstring(nl) + L"Evidence" + nl;
        for (const Evidence& e : f.evidence) out += L"  " + (e.source.empty() ? std::wstring(L"(source not named)") : e.source) + L": " + e.detail + nl;
    }
    return out;
}

}  // namespace pchc
