#include "core/export/report_export.h"

#include <algorithm>

namespace pchc::exporting {

std::vector<std::size_t> findingsBySeverity(const Report& report) {
    std::vector<std::size_t> order(report.findings.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return severityRank(report.findings[a].status) > severityRank(report.findings[b].status);
    });
    return order;
}

}  // namespace pchc::exporting
