#include <fstream>
#include <sstream>

#include "core/compare/report_reader.h"
#include "core/export/report_export.h"
#include "sample_report.h"
#include "test_support.h"

using namespace pchc;

namespace {

Report realReport() {
    std::ifstream in(std::string(PCHC_SOURCE_DIR) + "/tests/fixtures/real-pc-2026-12-08.json", std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    auto r = compare::readReportJson(ss.str());
    CHECK(r.ok());
    return r ? *r : Report{};
}

bool has(const std::string& s, const char* what) { return s.find(what) != std::string::npos; }

}  // namespace

TEST_CASE("overview export: HTML has the At a glance tables before the category overview") {
    const std::string html = exporting::toHtml(realReport());
    CHECK(has(html, "<h2 id=\"overview\">At a glance</h2>"));
    CHECK(has(html, "<a href=\"#overview\">At a glance</a>"));
    CHECK(html.find("At a glance</h2>") < html.find("Overview by category"));
    CHECK(has(html, "<caption>Specifications and health</caption>"));
    CHECK(has(html, "<caption>Uptime and lifetime</caption>"));
    CHECK(has(html, "<td>Processor</td><td>Intel Core i9-9900K CPU @ 3.60GHz \xC2\xB7 8 cores / 16 threads \xC2\xB7 3.6 GHz base</td>"));
    CHECK(has(html, "15,711 h powered on (1.8 years)"));
    CHECK(has(html, "<span class=\"badge s-confirmed\"><i>&#10005;</i>Problem</span>"));  // Stability
    CHECK(has(html, ">Drive counter</span>"));
}

TEST_CASE("overview export: text has aligned At a glance lines with the status in brackets") {
    const std::string text = exporting::toText(realReport());
    CHECK(has(text, "\nAt a glance\n-----------\n"));
    CHECK(has(text, "    Processor            Intel Core i9-9900K CPU @ 3.60GHz \xC2\xB7 8 cores / 16 threads \xC2\xB7 3.6 GHz base  [Good (1 not verified)]\n"));
    CHECK(has(text, "    Stability            "));
    CHECK(has(text, "  [Problem]\n"));
    CHECK(has(text, "    Fast Startup         On: "));
    CHECK(text.find("At a glance") < text.find("Overview by category"));
}

TEST_CASE("overview export: an empty report has no At a glance section, and values are escaped") {
    CHECK(!has(exporting::toHtml(Report{}), "At a glance"));
    CHECK(!has(exporting::toText(Report{}), "At a glance"));
    Report r = test::makeSampleReport();
    r.components.push_back({L"system/os", Category::System, L"Operating system",
                            {{L"os.name", Value{std::wstring(L"<script>Windows")}, L"", L"test"}}});
    const std::string html = exporting::toHtml(r);
    CHECK(has(html, "&lt;script&gt;Windows"));
    CHECK(!has(html, "<script>Windows"));
}

TEST_CASE("guide export: HTML has the Health summary and What you can do before At a glance") {
    const std::string html = exporting::toHtml(realReport());
    CHECK(has(html, "<h2 id=\"health\">Health summary</h2>"));
    CHECK(has(html, "<a href=\"#health\">Health summary</a><a href=\"#tips\">What you can do</a>"));
    CHECK(html.find("id=\"health\"") < html.find("id=\"tips\""));
    CHECK(html.find("id=\"tips\"") < html.find("id=\"overview\""));
    CHECK(has(html, "<b>Needs attention</b>"));
    CHECK(has(html, "<caption>Top issues</caption>"));
    CHECK(has(html, "<caption>What&#39;s healthy</caption>") || has(html, "<caption>What's healthy</caption>"));
    CHECK(has(html, "Suggestions only: PC Health Check never changes anything"));
    CHECK(has(html, "Find out why the PC switches off by itself"));
    CHECK(has(html, "<ol class=\"steps\"><li>"));
    CHECK(has(html, "Advanced (some risk)"));
    // Exports do not claim live or saved: the file itself is the record.
    CHECK(!has(html, "live results"));
}

TEST_CASE("guide export: no Health summary or tips for a report without findings") {
    const std::string html = exporting::toHtml(Report{});
    CHECK(!has(html, "id=\"health\""));
    CHECK(!has(html, "id=\"tips\""));
    CHECK(!has(exporting::toText(Report{}), "HEALTH SUMMARY"));
}

TEST_CASE("guide export: text has the Health summary and numbered tips before At a glance") {
    const std::string text = exporting::toText(realReport());
    const auto health = text.find("\nHealth summary\n--------------\n");
    const auto tips = text.find("\nWhat you can do (");
    CHECK(health != std::string::npos);
    CHECK(health < tips);
    CHECK(tips < text.find("\nAt a glance\n"));
    CHECK(has(text, "  Verdict : Needs attention: 1 problem"));
    CHECK(has(text, "    * [Problem] The PC switched off without shutting down properly"));
    CHECK(has(text, "  Suggestions only: PC Health Check never changes anything on the PC.\n"));
    CHECK(has(text, "  1. Find out why the PC switches off by itself [Moderate]\n"));
    CHECK(has(text, "     Steps:\n       1) "));
}
