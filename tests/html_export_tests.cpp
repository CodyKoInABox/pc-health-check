#include <string>

#include "core/export/report_export.h"
#include "sample_report.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::exporting;

namespace {
bool contains(const std::string& hay, std::string_view needle) { return hay.find(needle) != std::string::npos; }
std::size_t indexOf(const std::string& hay, std::string_view needle) { return hay.find(needle); }
}  // namespace

TEST_CASE("html: document is self-contained (no scripts, no external references)") {
    const std::string h = toHtml(test::makeSampleReport());
    CHECK(h.rfind("<!DOCTYPE html>", 0) == 0);
    CHECK(contains(h, "<meta charset=\"utf-8\">"));
    CHECK(contains(h, "<style>"));
    CHECK(!contains(h, "<script"));
    CHECK(!contains(h, "http://") && !contains(h, "https://"));
    CHECK(!contains(h, "<link") && !contains(h, "<img") && !contains(h, "<iframe") && !contains(h, "src="));
    CHECK(!contains(h, "url("));
    CHECK(contains(h, "default-src 'none'"));
}

TEST_CASE("html: classic utility look uses Segoe UI with Tahoma fallback") {
    const std::string h = toHtml(Report{});
    CHECK(contains(h, "\"Segoe UI\",Tahoma"));
    CHECK(contains(h, "tbody tr:hover td"));
}

TEST_CASE("html: every user-controlled string is escaped") {
    const std::string h = toHtml(test::makeSampleReport());
    CHECK(contains(h, "LAB-PC&lt;1&gt;"));
    CHECK(!contains(h, "LAB-PC<1>"));
    CHECK(contains(h, "Page file is &lt;small&gt; &amp; may limit crash dumps"));
    CHECK(contains(h, "Samsung SSD &quot;980&quot; 1TB"));
    CHECK(!contains(h, "<small>"));
}

TEST_CASE("html: hostile input cannot break out of the page") {
    Report r;
    r.machineName = L"</title><script>alert(1)</script>";
    Finding f;
    f.status = Status::Confirmed;
    f.title = L"\"><img src=x onerror=alert(1)>";
    f.explanation = L"<b>bold</b>";
    f.evidence.push_back({L"</td>", L"&amp; <!-- x -->"});
    r.findings.push_back(f);
    Component c;
    c.name = L"<iframe>";
    c.properties.push_back({L"k<", Value{std::wstring{L"</script>"}}, L"<u>", L"'src'"});
    r.components.push_back(c);
    const std::string h = toHtml(r);
    CHECK(!contains(h, "<script"));
    CHECK(!contains(h, "<img"));
    CHECK(!contains(h, "<iframe"));
    CHECK(!contains(h, "<b>bold"));
    CHECK(!contains(h, "<!-- x"));
    CHECK(contains(h, "&lt;/title&gt;&lt;script&gt;"));
    CHECK(contains(h, "&amp;amp; &lt;!-- x --&gt;"));
}

TEST_CASE("html: confirmed, possible and unavailable sections stay separate and ordered") {
    const std::string h = toHtml(test::makeSampleReport());
    const auto c = indexOf(h, "id=\"confirmed\"");
    const auto p = indexOf(h, "id=\"possible\"");
    const auto u = indexOf(h, "id=\"unavailable\"");
    const auto o = indexOf(h, "id=\"ok\"");
    CHECK(c != std::string::npos && c < p && p < u && u < o);
    CHECK(indexOf(h, "Reallocated sectors: 24") > c && indexOf(h, "Reallocated sectors: 24") < p);
    CHECK(indexOf(h, "CPU temperature could not be read") > u && indexOf(h, "CPU temperature could not be read") < o);
    CHECK(contains(h, "Confirmed problems <span class=\"n\">(1)</span>"));
    CHECK(contains(h, "Could not verify <span class=\"n\">(1)</span>"));  // Same term as the Summary tab.
    CHECK(contains(h, "<a href=\"#unavailable\">Could not verify</a>"));
}

TEST_CASE("html: unavailable values show the reason and are styled as unavailable") {
    const std::string h = toHtml(test::makeSampleReport());
    CHECK(contains(h, "<span class=\"na\">Unavailable &mdash; Needs administrator rights.</span>"));
    CHECK(contains(h, "<span class=\"na\">Unavailable &mdash; no reason recorded</span>"));
    CHECK(contains(h, "<td>36.5 \xC2\xB0" "C</td>"));
}

TEST_CASE("html: empty report is honest about not having checked anything") {
    const std::string h = toHtml(Report{});
    CHECK(contains(h, "No results were recorded, so nothing has been verified."));
    CHECK(contains(h, "No checks were run."));
    CHECK(contains(h, "No components were inspected."));
    CHECK(contains(h, "Not checked"));
    CHECK(!contains(h, "badge s-ok"));
}

TEST_CASE("html: output is deterministic and tags are balanced for the main containers") {
    const std::string h = toHtml(test::makeSampleReport());
    CHECK(h == toHtml(test::makeSampleReport()));
    auto count = [&](std::string_view t) {
        std::size_t n = 0;
        for (std::size_t i = h.find(t); i != std::string::npos; i = h.find(t, i + 1)) ++n;
        return n;
    };
    CHECK(count("<table") == count("</table>"));
    CHECK(count("<tr>") == count("</tr>"));
    CHECK(count("<div") == count("</div>"));
}

TEST_CASE("html: badges carry a glyph so colour is never the only signal") {
    const std::string h = toHtml(test::makeSampleReport());
    CHECK(contains(h, "<span class=\"badge s-confirmed\"><i>&#10005;</i>Problem</span>"));
    CHECK(contains(h, "<span class=\"badge s-possible\"><i>!</i>Possible problem</span>"));
    CHECK(contains(h, "<span class=\"badge s-unavailable\"><i>?</i>Unavailable</span>"));
    CHECK(contains(h, "<span class=\"badge s-ok\"><i>&#10003;</i>Completed</span>"));
}
