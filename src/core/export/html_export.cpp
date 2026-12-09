// Self-contained HTML exporter: one file, inline CSS, no scripts, no external references.
// The look follows the 2010s Windows utility style of the app (Segoe UI, light tables with
// subtle grid lines and row hover, small status badges, restrained colours).
#include <algorithm>
#include <string_view>
#include <variant>

#include "core/dashboard/dashboard.h"
#include "core/export/encoding.h"
#include "core/export/report_export.h"
#include "core/export/timefmt.h"
#include "core/guide/health_summary.h"
#include "core/guide/plain_text.h"
#include "core/guide/recommendations.h"
#include "core/guide/sheet.h"

namespace pchc::exporting {
namespace {

constexpr std::string_view kCss = R"CSS(
html{background:#f0f0f0}
body{margin:0;padding:16px;font:13px/1.45 "Segoe UI",Tahoma,Arial,sans-serif;color:#1e1e1e}
.page{max-width:1020px;margin:0 auto;background:#fff;border:1px solid #c9c9c9;padding:18px 24px 14px}
h1{margin:0 0 2px;font-size:22px;font-weight:400;color:#1e395b}
h2{margin:26px 0 8px;padding-bottom:3px;font-size:16px;font-weight:400;color:#1e395b;border-bottom:1px solid #d9d9d9}
h3{margin:16px 0 4px;font-size:13px;font-weight:600;color:#333}
h2 .n{color:#777;font-size:13px}
a{color:#0b5fa5}
.sub{color:#666;margin:0 0 10px}
.nav{margin:8px 0 0;font-size:12px}
.nav a{margin-right:12px}
table{border-collapse:collapse;width:100%;margin:0 0 6px;font-size:12px}
th{text-align:left;font-weight:600;color:#333;background:#f6f7f8;border:1px solid #dcdcdc;padding:3px 8px;white-space:nowrap}
td{border:1px solid #e3e3e3;padding:3px 8px;vertical-align:top}
tbody tr:hover td{background:#e8f2fc}
caption{text-align:left;font-weight:600;padding:8px 0 3px;color:#333}
td.num,th.num{text-align:right;width:84px}
table.meta{width:auto;min-width:420px}
table.meta th{background:#f6f7f8;font-weight:600}
.badge{display:inline-block;padding:0 6px;border:1px solid;border-radius:2px;font-size:11px;line-height:17px;white-space:nowrap}
.s-confirmed{color:#a12622;background:#fdeceb;border-color:#e2aaa7}
.s-possible{color:#8a5a00;background:#fff4d9;border-color:#e3c677}
.s-unavailable{color:#555;background:#f1f1f1;border-color:#c4c4c4}
.s-ok{color:#2b6b2f;background:#e9f5ea;border-color:#a7d1a9}
.s-info{color:#2a5d8f;background:#e8f1fa;border-color:#a9c6e3}
.badge i{display:inline-block;width:13px;height:13px;margin:0 4px 0 -3px;border-radius:50%;color:#fff;font:bold 10px/13px "Segoe UI",Tahoma,Arial,sans-serif;text-align:center;vertical-align:-2px}
.s-confirmed i{background:#c9302c}
.s-possible i{background:#d9a100}
.s-unavailable i{background:#8c8c8c}
.s-ok i{background:#3a9a3f}
.s-info i{background:#3a7bbf}
.s-none{color:#777;background:#fff;border-color:#c4c4c4;border-style:dashed}
.verdict{margin:12px 0 0;padding:8px 12px;border:1px solid;border-left-width:5px}
.verdict.s-confirmed,.verdict.s-possible,.verdict.s-unavailable,.verdict.s-ok{color:#1e1e1e}
.verdict b{font-size:14px;font-weight:600}
.verdict .note{margin-top:2px;color:#444}
.f-title{font-weight:600}
.f-sub{color:#555}
.detail{margin:3px 0 0;color:#333;white-space:pre-wrap}
.detail .k{color:#666}
.ev{margin:2px 0 0;color:#555;font-size:11.5px;white-space:pre-wrap}
.tag{display:inline-block;margin:3px 4px 0 0;padding:0 5px;border:1px solid #cfd8e3;border-radius:2px;background:#f4f7fa;color:#456;font-size:11px}
.na{color:#6a6a6a;font-style:italic}
.src{color:#666}
.empty{color:#666;font-style:italic;margin:4px 0}
ol.steps{margin:4px 0 0;padding-left:22px}
.notice{margin:4px 0 8px;padding:5px 10px;border:1px solid #a9c6e3;background:#e8f1fa;color:#1e395b}
.foot{margin-top:22px;padding-top:8px;border-top:1px solid #e0e0e0;color:#777;font-size:11px}
@media print{html{background:#fff}body{padding:0}.page{border:0;max-width:none;padding:0}.nav{display:none}tbody tr:hover td{background:none}}
)CSS";

// Same glyphs as the status icons in the app, so colour is never the only signal.
std::string_view glyph(Status s) {
    switch (s) {
        case Status::Ok: return "&#10003;";
        case Status::Info: return "i";
        case Status::Unavailable: return "?";
        case Status::Possible: return "!";
        case Status::Confirmed: return "&#10005;";
    }
    return "";
}

class Html {
public:
    explicit Html(std::string& out) : o_(out) {}

    Html& raw(std::string_view s) {
        o_ += s;
        return *this;
    }
    Html& text(std::wstring_view s) {
        appendHtmlEscaped(o_, s);
        return *this;
    }
    Html& text(std::string_view s) {
        appendHtmlEscaped(o_, s);
        return *this;
    }
    Html& text(const char* s) { return text(std::string_view(s)); }
    Html& text(const std::wstring& s) { return text(std::wstring_view(s)); }
    Html& num(std::size_t n) {
        o_ += std::to_string(n);
        return *this;
    }

    // <span class="badge s-..."> for a status; `label` overrides the default text.
    Html& badge(Status s, std::wstring_view label = {}) {
        raw("<span class=\"badge s-").raw(toId(s)).raw("\"><i>").raw(glyph(s)).raw("</i>");
        return text(label.empty() ? toString(s) : label).raw("</span>");
    }

private:
    std::string& o_;
};

void lines(Html& h, std::string_view cls, std::wstring_view label, std::wstring_view value) {
    if (value.empty()) return;
    h.raw("<div class=\"").raw(cls).raw("\"><span class=\"k\">").text(label).raw("</span> ").text(value).raw("</div>");
}

void findingRow(Html& h, const Finding& f) {
    h.raw("<tr><td>").text(toString(f.category)).raw("</td><td>");
    h.raw("<div class=\"f-title\">").text(f.title.empty() ? f.ruleId : f.title).raw("</div>");
    if (!f.subject.empty()) h.raw("<div class=\"f-sub\">").text(f.subject).raw("</div>");
    lines(h, "detail", L"What it means:", f.explanation);
    lines(h, "detail", L"What you can do:", f.recommendation);
    for (const Evidence& e : f.evidence) {
        h.raw("<div class=\"ev\">Evidence: ").text(e.source);
        if (!e.detail.empty()) h.raw(": ").text(e.detail);
        h.raw("</div>");
    }
    for (Tag t : kAllTags)
        if (f.tags.has(t)) h.raw("<span class=\"tag\">").text(toId(t)).raw("</span>");
    if (!f.ruleId.empty()) h.raw("<div class=\"ev\">Rule: ").text(f.ruleId).raw("</div>");
    h.raw("</td></tr>\n");
}

void findingSection(Html& h, const Report& r, const std::vector<std::size_t>& order, std::string_view anchor,
                    std::wstring_view title, Status group, bool includeInfo, const char* emptyText) {
    auto belongs = [&](const Finding& f) {
        return includeInfo ? severityRank(f.status) == 0 : f.status == group;
    };
    std::size_t n = 0;
    for (std::size_t i : order)
        if (belongs(r.findings[i])) ++n;

    h.raw("<h2 id=\"").raw(anchor).raw("\">").text(title).raw(" <span class=\"n\">(").num(n).raw(")</span></h2>\n");
    if (n == 0) {
        h.raw("<p class=\"empty\">").text(emptyText).raw("</p>\n");
        return;
    }
    h.raw("<table><thead><tr><th style=\"width:110px\">Area</th><th>Finding</th></tr></thead><tbody>\n");
    for (std::size_t i : order)
        if (belongs(r.findings[i])) findingRow(h, r.findings[i]);
    h.raw("</tbody></table>\n");
}

void valueCell(Html& h, const Property& p) {
    if (const auto* u = std::get_if<Unavailable>(&p.value)) {
        h.raw("<td><span class=\"na\">Unavailable");
        h.raw(" &mdash; ").text(u->reason.empty() ? std::wstring_view(L"no reason recorded") : std::wstring_view(u->reason));
        h.raw("</span></td>");
        return;
    }
    h.raw("<td>").text(formatValue(p.value));
    if (!p.unit.empty()) h.raw(" ").text(p.unit);
    h.raw("</td>");
}

// The app's Overview page: specs with a status per part, then uptime and lifetime figures.
void overviewSection(Html& h, const Report& r) {
    if (r.components.empty()) return;
    const dashboard::Dashboard d = dashboard::buildDashboard(r);
    h.raw("<h2 id=\"overview\">At a glance</h2>\n");
    for (const dashboard::Section& s : d.sections) {
        const bool lifetime = &s != &d.sections.front();
        h.raw("<table><caption>").text(s.title).raw("</caption>\n<thead><tr><th style=\"width:150px\">Item</th><th>Value</th>");
        h.raw(lifetime ? "<th style=\"width:150px\">Kind</th>" : "<th style=\"width:150px\">Status</th>").raw("</tr></thead><tbody>\n");
        for (const dashboard::Row& row : s.rows) {
            h.raw("<tr><td>").text(row.item).raw("</td><td>").text(row.value).raw("</td><td>");
            if (row.health.word == L"Not checked") h.raw("<span class=\"badge s-none\">Not checked</span>");
            else h.badge(row.health.status, row.health.word);
            h.raw("</td></tr>\n");
        }
        h.raw("</tbody></table>\n");
    }
    h.raw("<p class=\"sub\">").text(d.sections.size() > 1 ? d.sections[1].meaning : std::wstring()).raw("</p>\n");
}

// The app's Health summary page: the verdict in words, top issues, what's healthy, what couldn't be checked.
void healthSection(Html& h, const guide::HealthSummary& s) {
    h.raw("<h2 id=\"health\">Health summary</h2>\n");
    h.raw("<div class=\"verdict s-").raw(toId(guide::verdictStatus(s.verdict))).raw("\"><b>").text(guide::verdictWord(s.verdict));
    h.raw("</b><div class=\"note\">").text(s.sentence).raw("</div></div>\n");
    h.raw("<p class=\"sub\">").text(s.context).raw("</p>\n");

    h.raw("<table><caption>Top issues</caption>\n<thead><tr><th>Issue</th><th>About</th><th style=\"width:130px\">Status</th></tr></thead><tbody>\n");
    for (const guide::Issue& is : s.issues) {
        h.raw("<tr><td><div class=\"f-title\">").text(is.headline).raw("</div><div class=\"f-sub\">").text(is.why).raw("</div></td><td>");
        h.text(guide::shortList(is.subjects, is.subjects.size())).raw("</td><td>");
        h.badge(is.status, guide::statusWord(is.status)).raw("</td></tr>\n");
    }
    if (s.moreIssues > 0)
        h.raw("<tr><td colspan=\"3\">And ").num(s.moreIssues).raw(" more, listed under Problems and Possible problems below.</td></tr>\n");
    if (s.issues.empty()) h.raw("<tr><td colspan=\"3\" class=\"empty\">No problems found.</td></tr>\n");
    h.raw("</tbody></table>\n");

    if (!s.healthy.empty()) {
        h.raw("<table><caption>What's healthy</caption>\n<thead><tr><th style=\"width:150px\">Part</th><th>Checked and good</th></tr></thead><tbody>\n");
        for (const guide::HealthyPart& p : s.healthy) h.raw("<tr><td>").text(p.item).raw("</td><td>").text(p.value).raw("</td></tr>\n");
        h.raw("</tbody></table>\n");
    }
    if (!s.unchecked.empty()) {
        h.raw("<table><caption>Couldn't check</caption>\n<thead><tr><th>What</th><th>How to get it</th></tr></thead><tbody>\n");
        for (const guide::Unchecked& u : s.unchecked) {
            h.raw("<tr><td>").text(u.what);
            if (!u.reason.empty()) h.raw("<div class=\"ev\">").text(u.reason).raw("</div>");
            h.raw("</td><td>").text(u.how).raw("</td></tr>\n");
        }
        h.raw("</tbody></table>\n");
    }
}

// The app's What you can do page: manual tips with why, steps, benefit and difficulty.
void tipsSection(Html& h, const std::vector<guide::Tip>& tips) {
    h.raw("<h2 id=\"tips\">What you can do <span class=\"n\">(").num(tips.size()).raw(")</span></h2>\n");
    h.raw("<p class=\"notice\">Suggestions only: PC Health Check never changes anything on the PC. Each tip says why it is shown "
          "and how to do it yourself.</p>\n");
    if (tips.empty()) {
        h.raw("<p class=\"empty\">No finding in this check-up calls for a tip.</p>\n");
        return;
    }
    h.raw("<table><thead><tr><th>Tip</th><th style=\"width:150px\">Difficulty</th></tr></thead><tbody>\n");
    for (const guide::Tip& t : tips) {
        h.raw("<tr><td><div class=\"f-title\">").text(t.title).raw("</div>");
        lines(h, "detail", L"Why:", t.lead);
        const std::size_t n = std::min(t.evidence.size(), guide::kMaxTipEvidence);
        for (std::size_t i = 0; i < n; ++i) h.raw("<div class=\"ev\">Evidence: ").text(t.evidence[i]).raw("</div>");
        if (t.evidence.size() > n) h.raw("<div class=\"ev\">and ").num(t.evidence.size() - n).raw(" more</div>");
        h.raw("<ol class=\"steps\">");
        for (const std::wstring& step : t.steps) h.raw("<li>").text(step).raw("</li>");
        h.raw("</ol>");
        lines(h, "detail", L"What you gain:", t.benefit);
        h.raw("</td><td>").text(guide::difficultyWord(t.difficulty)).raw("</td></tr>\n");
    }
    h.raw("</tbody></table>\n");
}

}  // namespace

std::string toHtml(const Report& r) {
    std::string out;
    out.reserve(16 * 1024 + r.components.size() * 1024 + r.findings.size() * 1024);
    Html h(out);

    const std::wstring machine = r.machineName.empty() ? std::wstring(L"unknown computer") : r.machineName;

    h.raw("<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n");
    h.raw("<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">\n");
    h.raw("<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n");
    h.raw("<meta name=\"generator\" content=\"PC Health Check ").text(r.toolVersion).raw("\">\n");
    h.raw("<title>PC Health Check &ndash; ").text(machine).raw("</title>\n<style>").raw(kCss).raw("</style>\n</head>\n<body>\n<div class=\"page\">\n");

    h.raw("<h1>PC Health Check</h1>\n<p class=\"sub\">System report for ").text(machine).raw("</p>\n");
    h.raw("<table class=\"meta\"><tbody>\n");
    h.raw("<tr><th>Computer</th><td>").text(machine).raw("</td></tr>\n");
    h.raw("<tr><th>Started</th><td>").text(formatDisplayUtc(r.startedUnixMs)).raw("</td></tr>\n");
    h.raw("<tr><th>Finished</th><td>").text(formatDisplayUtc(r.finishedUnixMs)).raw("</td></tr>\n");
    h.raw("<tr><th>Run as</th><td>")
        .text(r.elevated ? "Administrator" : "Standard user (some data needs administrator rights)")
        .raw("</td></tr>\n");
    h.raw("<tr><th>Tool version</th><td>").text(r.toolVersion).raw(" (report schema ").num(Report::kSchemaVersion).raw(")</td></tr>\n");
    h.raw("</tbody></table>\n");
    const guide::HealthSummary health = guide::buildHealthSummary(r, guide::RunContext{false, {}, false});
    const bool checked = health.verdict != guide::Verdict::NotChecked;
    const std::vector<guide::Tip> tips = guide::recommendations(r);
    h.raw("<p class=\"nav\"><a href=\"#summary\">Summary</a>");
    if (checked) h.raw("<a href=\"#health\">Health summary</a><a href=\"#tips\">What you can do</a>");
    if (!r.components.empty()) h.raw("<a href=\"#overview\">At a glance</a>");
    h.raw("<a href=\"#confirmed\">Problems</a>"
          "<a href=\"#possible\">Possible problems</a><a href=\"#unavailable\">Could not verify</a>"
          "<a href=\"#ok\">OK</a><a href=\"#details\">Details</a><a href=\"#checks\">Checks that ran</a></p>\n");

    const Verdict verdict = makeVerdict(r);
    h.raw("<div class=\"verdict s-").raw(toId(verdict.severity)).raw("\" id=\"summary\"><b>").text(verdict.headline).raw("</b>");
    if (!verdict.note.empty()) h.raw("<div class=\"note\">").text(verdict.note).raw("</div>");
    h.raw("</div>\n");

    if (checked) {
        healthSection(h, health);
        tipsSection(h, tips);
    }
    overviewSection(h, r);

    h.raw("<h2>Overview by category</h2>\n<table><thead><tr><th>Category</th><th>Status</th><th class=\"num\">Problems</th>"
          "<th class=\"num\">Possible</th><th class=\"num\">Not verified</th><th class=\"num\">OK</th></tr></thead><tbody>\n");
    for (const CategorySummary& s : summarize(r.findings)) {
        h.raw("<tr><td>").text(toString(s.category)).raw("</td><td>");
        if (s.checked()) {
            h.badge(s.worst);
        } else {
            h.raw("<span class=\"badge s-none\">Not checked</span>");
        }
        h.raw("</td>");
        for (std::size_t n : {s.confirmed, s.possible, s.unavailable, s.ok}) {
            h.raw("<td class=\"num\">");
            if (s.checked()) h.num(n);
            else h.raw("&ndash;");
            h.raw("</td>");
        }
        h.raw("</tr>\n");
    }
    h.raw("</tbody></table>\n");

    const auto order = findingsBySeverity(r);
    findingSection(h, r, order, "confirmed", L"Confirmed problems", Status::Confirmed, false,
                   "None. (This does not mean everything was checked; see the overview above.)");
    findingSection(h, r, order, "possible", L"Possible problems", Status::Possible, false, "None.");
    findingSection(h, r, order, "unavailable", L"Could not verify", Status::Unavailable, false, "None.");
    findingSection(h, r, order, "ok", L"OK and informational", Status::Ok, true, "None.");

    h.raw("<h2 id=\"details\">Details</h2>\n");
    if (r.components.empty()) h.raw("<p class=\"empty\">No components were inspected.</p>\n");
    for (const Component& c : r.components) {
        h.raw("<table><caption>").text(c.name).raw(" <span class=\"src\">&middot; ").text(toString(c.category)).raw("</span></caption>\n");
        h.raw("<thead><tr><th style=\"width:30%\">Property</th><th>Value</th><th style=\"width:30%\">Source</th></tr></thead><tbody>\n");
        if (c.properties.empty()) h.raw("<tr><td colspan=\"3\" class=\"na\">No properties recorded.</td></tr>\n");
        for (const Property& p : c.properties) {
            h.raw("<tr><td>").text(p.key).raw("</td>");
            valueCell(h, p);
            h.raw("<td class=\"src\">").text(p.source).raw("</td></tr>\n");
        }
        h.raw("</tbody></table>\n");
    }

    h.raw("<h2 id=\"checks\">Checks that ran</h2>\n");
    if (r.runs.empty()) {
        h.raw("<p class=\"empty\">No checks were run.</p>\n");
    } else {
        h.raw("<table><thead><tr><th>Check</th><th>Outcome</th><th class=\"num\">Time (ms)</th><th>Details</th></tr></thead><tbody>\n");
        for (const CollectorRun& run : r.runs) {
            const Status s = run.outcome == RunOutcome::Completed ? Status::Ok
                             : run.outcome == RunOutcome::Failed  ? Status::Confirmed
                             : run.outcome == RunOutcome::Partial ? Status::Possible
                                                                  : Status::Unavailable;
            h.raw("<tr><td>").text(run.name).raw("</td><td>").badge(s, toString(run.outcome)).raw("</td><td class=\"num\">");
            h.num(run.durationMs).raw("</td><td>").text(run.message).raw("</td></tr>\n");
        }
        h.raw("</tbody></table>\n");
    }

    h.raw("<div class=\"foot\">Generated by PC Health Check ").text(r.toolVersion);
    h.raw(". Read-only: nothing on this computer was changed. No data left this computer; this file has no scripts "
          "and loads nothing from the internet.</div>\n</div>\n</body>\n</html>\n");
    return out;
}

}  // namespace pchc::exporting
