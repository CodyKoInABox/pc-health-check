#include "core/compare/compare_export.h"

#include <cstdint>
#include <string_view>

#include "core/export/encoding.h"
#include "core/export/timefmt.h"

namespace pchc::compare {
namespace {

using exporting::appendHtmlEscaped;
using exporting::appendUtf8;

constexpr std::string_view kCss = R"CSS(
html{background:#f0f0f0}
body{margin:0;padding:16px;font:13px/1.45 "Segoe UI",Tahoma,Arial,sans-serif;color:#1e1e1e}
.page{max-width:1100px;margin:0 auto;background:#fff;border:1px solid #c9c9c9;padding:18px 24px 14px}
h1{margin:0 0 2px;font-size:22px;font-weight:400;color:#1e395b}
h2{margin:24px 0 6px;padding-bottom:3px;font-size:16px;font-weight:400;color:#1e395b;border-bottom:1px solid #d9d9d9}
h2 .n{color:#777;font-size:13px}
.sub{color:#666;margin:0 0 10px}
table{border-collapse:collapse;width:100%;margin:0 0 6px;font-size:12px}
th{text-align:left;font-weight:600;color:#333;background:#f6f7f8;border:1px solid #dcdcdc;padding:3px 8px;white-space:nowrap}
td{border:1px solid #e3e3e3;padding:3px 8px;vertical-align:top}
tbody tr:hover td{background:#e8f2fc}
table.meta{width:auto;min-width:520px}
.verdict{margin:12px 0 0;padding:8px 12px;border:1px solid #c4c4c4;border-left-width:5px;background:#fafafa}
.verdict.bad{border-color:#e2aaa7;background:#fdeceb}
.verdict.good{border-color:#a7d1a9;background:#e9f5ea}
.verdict b{font-size:14px;font-weight:600}
.warn{margin:10px 0 0;padding:6px 12px;border:1px solid #e3c677;border-left-width:5px;background:#fff4d9;color:#4a3300}
.warn ul{margin:2px 0 0;padding-left:18px}
.tag{display:inline-block;padding:0 6px;border:1px solid #c4c4c4;border-radius:2px;font-size:11px;line-height:17px;white-space:nowrap;background:#f1f1f1;color:#444}
.worse .tag{color:#a12622;background:#fdeceb;border-color:#e2aaa7}
.better .tag{color:#2b6b2f;background:#e9f5ea;border-color:#a7d1a9}
.worse td.chg{color:#a12622;font-weight:600}
.better td.chg{color:#2b6b2f;font-weight:600}
.minor td{color:#666}
.note{margin-top:2px;color:#555;font-size:11.5px}
.na{color:#6a6a6a;font-style:italic}
.sub2{color:#555}
.empty{color:#666;font-style:italic;margin:4px 0}
.foot{margin-top:22px;padding-top:8px;border-top:1px solid #e0e0e0;color:#777;font-size:11px}
@media print{html{background:#fff}body{padding:0}.page{border:0;max-width:none;padding:0}tbody tr:hover td{background:none}}
)CSS";

class Html {
public:
    explicit Html(std::string& o) : o_(o) {}
    Html& raw(std::string_view s) {
        o_ += s;
        return *this;
    }
    Html& text(std::wstring_view s) {
        appendHtmlEscaped(o_, s);
        return *this;
    }

private:
    std::string& o_;
};

std::wstring dateTime(std::int64_t ms) {
    if (ms <= 0) return L"unknown";
    std::wstring w;
    for (char c : exporting::formatDisplayUtc(ms)) w.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    return w;
}

const wchar_t* arrow(Direction d) {
    switch (d) {
        case Direction::Worse: return L"\u25B2 ";   // Up triangle.
        case Direction::Better: return L"\u25BC ";  // Down triangle.
        case Direction::Neutral: break;
    }
    return L"";
}

bool isNa(const std::wstring& s) { return s == L"not in older report" || s == L"not in newer report"; }

void metaRow(Html& h, const wchar_t* label, const ReportInfo& r) {
    h.raw("<tr><th>").text(label).raw("</th><td>");
    if (!r.source.empty()) h.text(r.source).raw("<br>");
    h.text(r.machine.empty() ? L"(unnamed computer)" : r.machine).raw("</td><td>").text(dateTime(r.startedUnixMs)).raw("</td><td>");
    h.text(r.toolVersion.empty() ? L"?" : r.toolVersion).raw("</td><td>").text(r.elevated ? L"Administrator" : L"Standard user");
    h.raw("</td></tr>\n");
}

}  // namespace

std::string toHtml(const Comparison& c) {
    std::string out;
    Html h(out);
    h.raw("<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n");
    h.raw("<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">\n");
    h.raw("<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n");
    h.raw("<title>PC Health Check &ndash; report comparison</title>\n<style>").raw(kCss).raw("</style>\n</head>\n<body>\n<div class=\"page\">\n");
    h.raw("<h1>Report comparison</h1>\n<p class=\"sub\">Time between the reports: ").text(describeInterval(c)).raw("</p>\n");

    const Summary& s = c.summary;
    const bool bad = s.newProblems + s.worsened > 0;
    const bool good = !bad && s.resolved + s.improved > 0;
    h.raw(bad ? "<div class=\"verdict bad\">" : good ? "<div class=\"verdict good\">" : "<div class=\"verdict\">");
    h.raw("<b>").text(headline(c)).raw("</b></div>\n");

    if (!c.warnings.empty()) {
        h.raw("<div class=\"warn\"><b>Read with care</b><ul>");
        for (const std::wstring& w : c.warnings) h.raw("<li>").text(w).raw("</li>");
        h.raw("</ul></div>\n");
    }

    h.raw("<h2>The two reports</h2>\n<table class=\"meta\"><thead><tr><th></th><th>Report</th><th>Started</th><th>Version</th><th>Run as</th></tr></thead><tbody>\n");
    metaRow(h, L"Older", c.older);
    metaRow(h, L"Newer", c.newer);
    h.raw("</tbody></table>\n");

    if (c.changes.empty()) h.raw("<p class=\"empty\">Nothing differs between the two reports in the values that were compared.</p>\n");
    std::size_t i = 0;
    while (i < c.changes.size()) {
        std::size_t j = i;
        while (j < c.changes.size() && c.changes[j].group == c.changes[i].group) ++j;
        h.raw("<h2>").text(groupTitle(c.changes[i].group)).raw(" <span class=\"n\">(").text(std::to_wstring(j - i)).raw(")</span></h2>\n");
        h.raw("<table><thead><tr><th>Result</th><th>Item</th><th>Older</th><th>Newer</th><th>Change</th></tr></thead><tbody>\n");
        for (std::size_t k = i; k < j; ++k) {
            const Change& ch = c.changes[k];
            const char* cls = ch.direction == Direction::Worse ? "worse" : ch.direction == Direction::Better ? "better" : "";
            h.raw("<tr class=\"").raw(cls).raw(ch.notable ? "" : " minor").raw("\"><td><span class=\"tag\">").text(arrow(ch.direction)).text(verdict(ch)).raw("</span></td><td>");
            h.text(ch.item);
            if (!ch.subject.empty()) h.raw("<div class=\"sub2\">").text(ch.subject).raw("</div>");
            h.raw("</td><td");
            if (isNa(ch.before)) h.raw(" class=\"na\"");
            h.raw(">").text(ch.before).raw("</td><td");
            if (isNa(ch.after)) h.raw(" class=\"na\"");
            h.raw(">").text(ch.after).raw("</td><td class=\"chg\">").text(ch.delta);
            if (!ch.note.empty()) h.raw("<div class=\"note\">").text(ch.note).raw("</div>");
            h.raw("</td></tr>\n");
        }
        h.raw("</tbody></table>\n");
        i = j;
    }
    h.raw("<div class=\"foot\">Generated by PC Health Check from two saved reports. Nothing was read from or changed on this computer. ");
    h.raw("A value missing from one report is shown as &ldquo;not in older/newer report&rdquo;, never as zero. Rates and estimates are labelled with what they are based on.</div>\n");
    h.raw("</div>\n</body>\n</html>\n");
    return out;
}

std::string toText(const Comparison& c) {
    std::string o;
    auto line = [&](std::wstring_view w) {
        appendUtf8(o, w);
        o += '\n';
    };
    line(L"PC Health Check - report comparison");
    line(L"===================================");
    line(L"");
    line(headline(c));
    line(L"Time between the reports: " + describeInterval(c));
    line(L"");
    for (const auto* r : {&c.older, &c.newer}) {
        line(std::wstring(r == &c.older ? L"Older: " : L"Newer: ") + (r->source.empty() ? L"" : r->source + L" - ") +
             (r->machine.empty() ? L"(unnamed computer)" : r->machine) + L", started " + dateTime(r->startedUnixMs) + L", version " +
             (r->toolVersion.empty() ? L"?" : r->toolVersion) + (r->elevated ? L", administrator" : L", standard user"));
    }
    if (!c.warnings.empty()) {
        line(L"");
        line(L"Read with care:");
        for (const std::wstring& w : c.warnings) line(L"  ! " + w);
    }
    std::size_t i = 0;
    while (i < c.changes.size()) {
        std::size_t j = i;
        while (j < c.changes.size() && c.changes[j].group == c.changes[i].group) ++j;
        const std::wstring title = std::wstring(groupTitle(c.changes[i].group)) + L" (" + std::to_wstring(j - i) + L")";
        line(L"");
        line(title);
        line(std::wstring(title.size(), L'-'));
        for (std::size_t k = i; k < j; ++k) {
            const Change& ch = c.changes[k];
            std::wstring head = L"[" + verdict(ch) + L"] " + (ch.subject.empty() ? L"" : ch.subject + L": ") + ch.item;
            line(head);
            std::wstring values = L"    " + ch.before + L" -> " + ch.after;
            if (!ch.delta.empty()) values += L"  (" + ch.delta + L")";
            line(values);
            if (!ch.note.empty()) line(L"    Note: " + ch.note);
        }
        i = j;
    }
    if (c.changes.empty()) {
        line(L"");
        line(L"Nothing differs between the two reports in the values that were compared.");
    }
    line(L"");
    line(L"A value missing from one report is shown as \"not in older/newer report\", never as zero.");
    return o;
}

std::wstring suggestedComparisonFileName(const Comparison& c, std::wstring_view ext) {
    auto ymd = [](std::int64_t ms) {
        if (ms <= 0) return std::wstring(L"unknown");
        const exporting::CivilTime t = exporting::civilFromUnixMs(ms);
        auto pad = [](int v, std::size_t width) {
            std::wstring s = std::to_wstring(v);
            return s.size() < width ? std::wstring(width - s.size(), L'0') + s : s;
        };
        return pad(t.year, 4) + pad(t.month, 2) + pad(t.day, 2);
    };
    std::wstring name = L"PC-Health-Check_compare_";
    const std::wstring machine = c.newer.machine;
    for (wchar_t ch : machine) {
        if ((ch >= L'a' && ch <= L'z') || (ch >= L'A' && ch <= L'Z') || (ch >= L'0' && ch <= L'9') || ch == L'-' || ch == L'_') name.push_back(ch);
    }
    if (!machine.empty()) name.push_back(L'_');
    name += ymd(c.older.startedUnixMs) + L"_" + ymd(c.newer.startedUnixMs) + L"." + std::wstring(ext);
    return name;
}

}  // namespace pchc::compare
