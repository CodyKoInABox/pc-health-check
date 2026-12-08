#include <string>

#include "core/compare/compare_export.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::compare;

namespace {

Comparison sample() {
    Report a, b;
    a.machineName = b.machineName = L"LAB<PC>";
    a.toolVersion = b.toolVersion = L"1.0";
    a.startedUnixMs = 1'700'000'000'000LL;
    b.startedUnixMs = a.startedUnixMs + 100 * 86'400'000LL;
    auto disk = [](std::int64_t wear, bool extra) {
        Component c;
        c.id = L"storage/disk-1";
        c.category = Category::Storage;
        c.name = L"Disk \"0\" <b>";
        c.properties.push_back({L"nvme.percentage_used", Value{wear}, L"%", L"test"});
        if (extra) c.properties.push_back({L"ata.pending_sectors", Value{std::int64_t{3}}, L"", L"test"});
        return c;
    };
    a.components.push_back(disk(10, false));
    b.components.push_back(disk(16, true));
    Finding f;
    f.ruleId = L"r.new";
    f.category = Category::Storage;
    f.status = Status::Confirmed;
    f.subject = L"Disk <0>";
    f.title = L"Bad & worse";
    b.findings.push_back(f);
    return compareReports(a, L"old.json", b, L"new & shiny.json");
}

}  // namespace

TEST_CASE("compare export: HTML is self-contained, escaped and says worse in words") {
    const std::string html = toHtml(sample());
    CHECK(html.find("<!DOCTYPE html>") == 0);
    CHECK(html.find("default-src 'none'") != std::string::npos);
    CHECK(html.find("<script") == std::string::npos);
    CHECK(html.find("http://") == std::string::npos && html.find("https://") == std::string::npos);
    CHECK(html.find("<b>Disk") == std::string::npos);  // The "<b>" in the name is escaped.
    CHECK(html.find("Disk &quot;0&quot; &lt;b&gt;") != std::string::npos);
    CHECK(html.find("new &amp; shiny.json") != std::string::npos);
    CHECK(html.find("Worse") != std::string::npos);
    CHECK(html.find("New problem") != std::string::npos);
    CHECK(html.find("not in older report") != std::string::npos);
    CHECK(html.find("Estimate, not a measurement") != std::string::npos);
    CHECK(html.find("1 new problem") != std::string::npos);
}

TEST_CASE("compare export: text lists every change with its old and new value") {
    const std::string text = toText(sample());
    CHECK(text.find("[Worse]") != std::string::npos);
    CHECK(text.find("10 % -> 16 %  (+6 %)") != std::string::npos);
    CHECK(text.find("not in older report -> 3") != std::string::npos);
    CHECK(text.find("Older: old.json") != std::string::npos);
    CHECK(text.find("Newer: new & shiny.json") != std::string::npos);
    CHECK(text.find("Time between the reports: 100 d") != std::string::npos);
}

TEST_CASE("compare export: an empty comparison says so instead of printing empty tables") {
    Report a, b;
    a.startedUnixMs = 1000;
    b.startedUnixMs = 2000;
    const Comparison c = compareReports(a, b);
    CHECK(toHtml(c).find("Nothing differs") != std::string::npos);
    CHECK(toText(c).find("Nothing differs") != std::string::npos);
}

TEST_CASE("compare export: suggested file name is legal and ordered by date") {
    const Comparison c = sample();
    const std::wstring name = suggestedComparisonFileName(c, L"html");
    CHECK(name == L"PC-Health-Check_compare_LABPC_20231114_20240222.html");
}
