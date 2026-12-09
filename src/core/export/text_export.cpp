// Plain-text exporter: for clipboards, forum posts and bug reports. Fixed layout, no wrapping
// (pasting into a proportional font must not depend on column alignment).
#include <algorithm>
#include <string_view>
#include <utility>
#include <variant>

#include "core/dashboard/dashboard.h"
#include "core/export/encoding.h"
#include "core/export/report_export.h"
#include "core/export/timefmt.h"
#include "core/guide/health_summary.h"
#include "core/guide/plain_text.h"
#include "core/guide/recommendations.h"
#include "core/guide/sheet.h"
#include "core/summary.h"

namespace pchc::exporting {
namespace {

struct Out {
    std::string s;

    Out& operator<<(std::string_view t) {
        s += t;
        return *this;
    }
    Out& operator<<(std::wstring_view t) {
        appendUtf8(s, t);
        return *this;
    }
    Out& operator<<(const std::wstring& t) { return *this << std::wstring_view(t); }
    Out& operator<<(const char* t) { return *this << std::string_view(t); }
    Out& operator<<(std::size_t n) {
        s += std::to_string(n);
        return *this;
    }
};

// Writes `text` after `prefix`; continuation lines are indented to the same column.
void block(Out& o, std::string_view firstPrefix, std::string_view contPrefix, std::wstring_view text) {
    bool first = true;
    std::size_t pos = 0;
    while (true) {
        const std::size_t nl = text.find(L'\n', pos);
        std::wstring_view line = text.substr(pos, nl == std::wstring_view::npos ? std::wstring_view::npos : nl - pos);
        if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);
        o << (first ? firstPrefix : contPrefix) << line << "\n";
        first = false;
        if (nl == std::wstring_view::npos) break;
        pos = nl + 1;
    }
}

void heading(Out& o, std::string_view title) {
    o << "\n" << title << "\n";
    for (std::size_t i = 0; i < title.size(); ++i) o << "-";
    o << "\n";
}

std::wstring valueText(const Property& p) {
    std::wstring v = formatValue(p.value);
    if (const auto* u = std::get_if<Unavailable>(&p.value)) {
        v += u->reason.empty() ? L" (no reason recorded)" : L" (" + u->reason + L")";
    } else if (!p.unit.empty()) {
        v += L" " + p.unit;
    }
    return v;
}

void writeFinding(Out& o, const Finding& f) {
    std::wstring head = L"[";
    head += toString(f.category);
    head += L"] ";
    head += f.subject.empty() ? f.title : f.subject + L": " + f.title;
    block(o, "  * ", "    ", head);
    if (!f.explanation.empty()) block(o, "      Meaning: ", "               ", f.explanation);
    if (!f.recommendation.empty()) block(o, "      Suggestion: ", "                  ", f.recommendation);
    for (const Evidence& e : f.evidence) block(o, "      Evidence: ", "                ", e.source + L": " + e.detail);
    std::string tags;
    for (Tag t : kAllTags) {
        if (!f.tags.has(t)) continue;
        if (!tags.empty()) tags += ", ";
        tags += toId(t);
    }
    if (!tags.empty()) o << "      Tags: " << tags << "\n";
    if (!f.ruleId.empty()) o << "      Rule: " << f.ruleId << "\n";
}

void findingGroup(Out& o, const Report& r, const std::vector<std::size_t>& order, Status group, const char* title,
                  const char* emptyText) {
    std::size_t n = 0;
    for (std::size_t i : order)
        if (r.findings[i].status == group) ++n;
    heading(o, std::string(title) + " (" + std::to_string(n) + ")");
    if (n == 0) {
        o << "  " << emptyText << "\n";
        return;
    }
    for (std::size_t i : order)
        if (r.findings[i].status == group) writeFinding(o, r.findings[i]);
}

// The app's Overview page as fixed-width lines: "  Processor        <value>  [Good]".
void overview(Out& o, const Report& r) {
    if (r.components.empty()) return;
    const dashboard::Dashboard d = dashboard::buildDashboard(r);
    heading(o, "At a glance");
    for (const dashboard::Section& s : d.sections) {
        o << "\n  " << s.title << "\n";
        for (const dashboard::Row& row : s.rows) {
            std::string item = toUtf8(row.item);
            std::size_t width = 0;  // Pad by characters, not bytes.
            for (unsigned char ch : item) width += (ch & 0xC0) != 0x80 ? 1 : 0;
            if (width < 20) item.append(20 - width, ' ');
            o << "    " << item << " " << row.value << "  [" << row.health.word << "]\n";
        }
    }
}

// The app's Health summary page in plain lines.
void health(Out& o, const guide::HealthSummary& s) {
    heading(o, "Health summary");
    block(o, "  Verdict : ", "            ", s.sentence);
    block(o, "  Checked : ", "            ", s.context);
    o << "\n  Top issues\n";
    for (const guide::Issue& is : s.issues) {
        std::wstring head = L"[" + std::wstring(guide::statusWord(is.status)) + L"] " + is.headline;
        if (!is.subjects.empty()) head += L" (" + guide::shortList(is.subjects, is.subjects.size()) + L")";
        block(o, "    * ", "      ", head);
        block(o, "      ", "      ", is.why);
    }
    if (s.moreIssues > 0) o << "    And " << s.moreIssues << " more, listed under the problems below.\n";
    if (s.issues.empty()) o << "    No problems found.\n";
    if (!s.healthy.empty()) {
        o << "\n  What's healthy\n";
        for (const guide::HealthyPart& p : s.healthy) block(o, "    * ", "      ", p.item + L": " + p.value);
    }
    if (!s.unchecked.empty()) {
        o << "\n  Couldn't check\n";
        for (const guide::Unchecked& u : s.unchecked) {
            block(o, "    * ", "      ", u.what);
            block(o, "      How: ", "           ", u.how);
        }
    }
}

// The app's What you can do page: numbered tips with why, steps, gain and difficulty.
void tips(Out& o, const std::vector<guide::Tip>& list) {
    heading(o, "What you can do (" + std::to_string(list.size()) + ")");
    o << "  Suggestions only: PC Health Check never changes anything on the PC.\n";
    if (list.empty()) o << "  No finding in this check-up calls for a tip.\n";
    for (std::size_t i = 0; i < list.size(); ++i) {
        const guide::Tip& t = list[i];
        o << "\n";
        block(o, "  " + std::to_string(i + 1) + ". ", "     ", t.title + L" [" + std::wstring(guide::difficultyWord(t.difficulty)) + L"]");
        block(o, "     Why: ", "          ", t.lead);
        const std::size_t n = std::min(t.evidence.size(), guide::kMaxTipEvidence);
        for (std::size_t e = 0; e < n; ++e) block(o, "          - ", "            ", t.evidence[e]);
        if (t.evidence.size() > n) o << "          - and " << (t.evidence.size() - n) << " more\n";
        o << "     Steps:\n";
        for (std::size_t k = 0; k < t.steps.size(); ++k)
            block(o, "       " + std::to_string(k + 1) + ") ", "          ", t.steps[k]);
        block(o, "     Gain: ", "           ", t.benefit);
    }
}

}  // namespace

std::string toText(const Report& r) {
    Out o;
    o << "PC Health Check " << r.toolVersion << " - system report\n";
    o << "================================================\n";
    o << "Computer : " << (r.machineName.empty() ? std::wstring(L"(unknown)") : r.machineName) << "\n";
    o << "Started  : " << formatDisplayUtc(r.startedUnixMs) << "\n";
    o << "Finished : " << formatDisplayUtc(r.finishedUnixMs) << "\n";
    o << "Run as   : " << (r.elevated ? "Administrator" : "Standard user (some data needs administrator rights)")
      << "\n";

    const Verdict verdict = makeVerdict(r);
    o << "\nRESULT: " << verdict.headline << "\n";
    if (!verdict.note.empty()) o << "        " << verdict.note << "\n";

    if (const guide::HealthSummary h = guide::buildHealthSummary(r, guide::RunContext{false, {}, false});
        h.verdict != guide::Verdict::NotChecked) {
        health(o, h);
        tips(o, guide::recommendations(r));
    }
    overview(o, r);

    const auto summary = summarize(r.findings);
    heading(o, "Overview by category");
    for (const CategorySummary& s : summary) {
        std::string line = "  ";
        std::string name = toUtf8(toString(s.category));
        name.resize(15, ' ');
        line += name;
        if (!s.checked()) {
            line += "not checked";
        } else {
            line += toUtf8(categoryHeadline(s));  // Same wording as the Summary tab.
        }
        o << line << "\n";
    }

    const auto order = findingsBySeverity(r);
    findingGroup(o, r, order, Status::Confirmed, "Confirmed problems", "None.");
    findingGroup(o, r, order, Status::Possible, "Possible problems", "None.");
    findingGroup(o, r, order, Status::Unavailable, "Could not verify", "None.");
    std::size_t good = 0;
    for (const Finding& f : r.findings)
        if (f.status == Status::Ok || f.status == Status::Info) ++good;
    heading(o, "OK and informational (" + std::to_string(good) + ")");
    if (good == 0) o << "  None.\n";
    for (std::size_t i : order)
        if (severityRank(r.findings[i].status) == 0) writeFinding(o, r.findings[i]);

    heading(o, "Details");
    if (r.components.empty()) o << "  No components were inspected.\n";
    for (const Component& c : r.components) {
        o << "\n  " << c.name << "  [" << toString(c.category) << "]\n";
        if (c.properties.empty()) o << "    (no properties recorded)\n";
        for (const Property& p : c.properties) {
            o << "    " << p.key << ": " << valueText(p);
            if (!p.source.empty()) o << "  [" << p.source << "]";
            o << "\n";
        }
    }

    heading(o, "Checks that ran");
    if (r.runs.empty()) o << "  No checks were run.\n";
    for (const CollectorRun& run : r.runs) {
        o << "  " << run.name << ": " << toString(run.outcome) << " (" << std::to_string(run.durationMs) << " ms)";
        if (!run.message.empty()) o << " - " << run.message;
        o << "\n";
    }
    o << "\nGenerated by PC Health Check. Read-only: nothing on this computer was changed.\n";
    return std::move(o.s);
}

}  // namespace pchc::exporting
