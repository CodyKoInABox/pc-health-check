#include "core/export/report_export.h"

#include <algorithm>

namespace pchc::exporting {

std::string exportReport(const Report& report, ReportFormat format) {
    switch (format) {
        case ReportFormat::Json: return toJson(report);
        case ReportFormat::Html: return toHtml(report);
        case ReportFormat::Text: return toText(report);
    }
    return {};
}

std::vector<std::size_t> findingsBySeverity(const Report& report) {
    std::vector<std::size_t> order(report.findings.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return severityRank(report.findings[a].status) > severityRank(report.findings[b].status);
    });
    return order;
}

}  // namespace pchc::exporting

namespace pchc::exporting {
namespace {

std::string countOf(std::size_t n, const char* singular, const char* plural) {
    return std::to_string(n) + " " + (n == 1 ? singular : plural);
}

}  // namespace

Verdict makeVerdict(const Report& report) {
    std::size_t confirmed = 0, possible = 0, unavailable = 0, verified = 0;
    for (const Finding& f : report.findings) {
        switch (f.status) {
            case Status::Confirmed: ++confirmed; break;
            case Status::Possible: ++possible; break;
            case Status::Unavailable: ++unavailable; break;
            case Status::Ok:
            case Status::Info: ++verified; break;
        }
    }
    std::size_t notRun = 0;
    for (const CollectorRun& r : report.runs)
        if (r.outcome != RunOutcome::Completed) ++notRun;

    Verdict v;
    if (report.findings.empty()) {
        v.severity = Status::Unavailable;
        v.headline = "No results were recorded, so nothing has been verified.";
    } else if (confirmed != 0) {
        v.severity = Status::Confirmed;
        v.headline = countOf(confirmed, "confirmed problem", "confirmed problems") + " found.";
        if (possible != 0)
            v.headline += " " + countOf(possible, "possible problem also needs", "possible problems also need") + " a look.";
    } else if (possible != 0) {
        v.severity = Status::Possible;
        v.headline = "No confirmed problems, but " + countOf(possible, "possible problem needs", "possible problems need") +
                     " a look.";
    } else if (verified == 0) {
        v.severity = Status::Unavailable;
        v.headline = "No problems were detected, but nothing could be verified.";
    } else {
        v.severity = Status::Ok;
        v.headline = "No problems were found by the checks that ran.";
    }

    if (unavailable != 0)
        v.note = countOf(unavailable, "item", "items") + " could not be verified; these are not counted as healthy.";
    if (notRun != 0) {
        if (!v.note.empty()) v.note += " ";
        v.note += countOf(notRun, "check", "checks") + " did not complete (skipped, cancelled, failed or partial); see the list of checks.";
    }
    return v;
}

}  // namespace pchc::exporting
