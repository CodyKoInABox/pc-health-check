#include <string>

#include "core/export/report_export.h"
#include "json_check.h"
#include "sample_report.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::exporting;

namespace {
bool contains(const std::string& hay, std::string_view needle) { return hay.find(needle) != std::string::npos; }
}  // namespace

TEST_CASE("json checker rejects malformed documents (sanity check of the test helper)") {
    CHECK(test::JsonChecker::valid("{\"a\": [1, 2.5e3, -0, true, null, \"x\\n\\u00e9\"]}"));
    CHECK(!test::JsonChecker::valid("{\"a\": }"));
    CHECK(!test::JsonChecker::valid("[1,]"));
    CHECK(!test::JsonChecker::valid("{\"a\": NaN}"));
    CHECK(!test::JsonChecker::valid("\"raw\ncontrol\""));
    CHECK(!test::JsonChecker::valid("[01]"));
    CHECK(!test::JsonChecker::valid("{} {}"));
}

TEST_CASE("json: empty report is valid and says nothing was checked") {
    const std::string j = toJson(Report{});
    CHECK(test::JsonChecker::valid(j));
    CHECK(contains(j, "\"schemaVersion\": 1"));
    CHECK(contains(j, "\"components\": []"));
    CHECK(contains(j, "\"findings\": []"));
    CHECK(contains(j, "\"collectors\": []"));
    CHECK(contains(j, "\"checked\": false"));
    CHECK(!contains(j, "\"checked\": true"));
}

TEST_CASE("json: sample report is valid JSON and keeps the three result classes apart") {
    const std::string j = toJson(test::makeSampleReport());
    CHECK(test::JsonChecker::valid(j));
    CHECK(contains(j, "\"status\": \"confirmed\""));
    CHECK(contains(j, "\"status\": \"possible\""));
    CHECK(contains(j, "\"status\": \"unavailable\""));
    CHECK(contains(j, "\"type\": \"unavailable\",\n"));
    CHECK(contains(j, "\"reason\": \"Needs administrator rights.\""));
    CHECK(contains(j, "\"tags\": [\n"));
    CHECK(contains(j, "\"wear\""));
    CHECK(contains(j, "\"startedUtc\": \"2001-09-09T01:46:40.123Z\""));
    CHECK(contains(j, "\"elevated\": true"));
}

TEST_CASE("json: strings are escaped, never injected") {
    const std::string j = toJson(test::makeSampleReport());
    CHECK(contains(j, "\"name\": \"Samsung SSD \\\"980\\\" 1TB\""));
    CHECK(contains(j, "\"name\": \"LAB-PC<1>\""));
    CHECK(contains(j, "\"explanation\": \"The drive has remapped bad sectors.\\nThis is a sign of wear.\""));
    CHECK(contains(j, "\\u00b0") == false);  // Non-ASCII is written as UTF-8, not \\u escapes.
    CHECK(contains(j, "\xC2\xB0" "C"));
}

TEST_CASE("json: value types are explicit and NaN never produces invalid JSON") {
    const std::string j = toJson(test::makeSampleReport());
    CHECK(contains(j, "\"type\": \"int\",\n          \"value\": 12345"));
    CHECK(contains(j, "\"type\": \"float\",\n          \"value\": 36.5"));
    CHECK(contains(j, "\"type\": \"bool\",\n          \"value\": false"));
    CHECK(contains(j, "\"type\": \"string\",\n          \"value\": \"3B4QFXO7\""));
    CHECK(contains(j, "\"value\": null,\n          \"special\": \"nan\""));
    CHECK(!contains(j, "NaN"));
}

TEST_CASE("json: a property whose reason is empty is still explicitly unavailable") {
    const std::string j = toJson(test::makeSampleReport());
    CHECK(contains(j, "\"type\": \"unavailable\",\n          \"reason\": \"\""));
}

TEST_CASE("json: output is deterministic") {
    CHECK(toJson(test::makeSampleReport()) == toJson(test::makeSampleReport()));
}

TEST_CASE("json: summary totals match the findings") {
    const std::string j = toJson(test::makeSampleReport());
    CHECK(contains(j, "\"totals\": {\n      \"confirmed\": 1,\n      \"possible\": 1,\n      \"unavailable\": 1,\n      \"ok\": 1\n    }"));
}

TEST_CASE("json: findingsBySeverity orders problems first and keeps ties stable") {
    const Report r = test::makeSampleReport();
    const auto order = findingsBySeverity(r);
    CHECK(order.size() == 4);
    CHECK(r.findings[order[0]].status == Status::Confirmed);
    CHECK(r.findings[order[1]].status == Status::Possible);
    CHECK(r.findings[order[2]].status == Status::Unavailable);
    CHECK(r.findings[order[3]].status == Status::Ok);
}
