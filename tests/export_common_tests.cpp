#include <initializer_list>
#include <string>

#include "core/export/report_export.h"
#include "sample_report.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::exporting;

TEST_CASE("export: findingsBySeverity orders problems first and keeps ties stable") {
    const Report r = test::makeSampleReport();
    const auto order = findingsBySeverity(r);
    CHECK(order.size() == 4);
    CHECK(r.findings[order[0]].status == Status::Confirmed);
    CHECK(r.findings[order[1]].status == Status::Possible);
    CHECK(r.findings[order[2]].status == Status::Unavailable);
    CHECK(r.findings[order[3]].status == Status::Ok);
}

namespace {
Report withStatuses(std::initializer_list<Status> statuses) {
    Report r;
    for (Status s : statuses) {
        Finding f;
        f.status = s;
        r.findings.push_back(f);
    }
    return r;
}
}  // namespace

TEST_CASE("verdict never calls a machine healthy without evidence") {
    CHECK(makeVerdict(Report{}).severity == Status::Unavailable);
    CHECK(makeVerdict(withStatuses({Status::Unavailable})).severity == Status::Unavailable);
    CHECK(makeVerdict(withStatuses({Status::Unavailable})).headline.find("nothing could be verified") != std::string::npos);
    const Verdict ok = makeVerdict(withStatuses({Status::Ok, Status::Info}));
    CHECK(ok.severity == Status::Ok && ok.note.empty());
    CHECK(makeVerdict(withStatuses({Status::Ok, Status::Possible})).severity == Status::Possible);
    CHECK(makeVerdict(withStatuses({Status::Possible, Status::Confirmed})).severity == Status::Confirmed);
    CHECK(makeVerdict(withStatuses({Status::Confirmed})).headline == "1 confirmed problem found.");
    CHECK(makeVerdict(withStatuses({Status::Ok, Status::Unavailable})).note.find("1 item could not be verified") == 0);
}

TEST_CASE("verdict mentions checks that did not complete") {
    const Verdict v = makeVerdict(test::makeSampleReport());
    CHECK(v.severity == Status::Confirmed);
    CHECK(v.note.find("2 checks did not complete") != std::string::npos);
}

TEST_CASE("exportReport dispatches to the matching serializer") {
    const Report r = test::makeSampleReport();
    CHECK(exportReport(r, ReportFormat::Json) == toJson(r));
    CHECK(exportReport(r, ReportFormat::Html) == toHtml(r));
    CHECK(exportReport(r, ReportFormat::Text) == toText(r));
}
