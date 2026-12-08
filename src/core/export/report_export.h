// Report serializers. All of them are pure functions of a `Report` and return UTF-8 bytes
// (no BOM, '\n' line endings); writing to disk is the caller's job.
//
//   JSON  Complete and machine readable, schema-versioned (see docs/REPORT-FORMAT.md).
//         This is the archive/comparison format.
//   HTML  Self-contained single file (inline CSS, no scripts, no network references).
//   Text  Plain text for clipboards, forums and bug reports.
//
// Every format keeps confirmed problems, possible problems and unavailable data apart, and
// states the reason for each unavailable value; none of them adds data the Report lacks.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "core/model.h"

namespace pchc::exporting {

std::string toJson(const Report& report);
std::string toHtml(const Report& report);
std::string toText(const Report& report);

// Indexes into `report.findings`, most severe first (Confirmed, Possible, Unavailable, then
// Ok/Info), keeping the original order inside each group.
std::vector<std::size_t> findingsBySeverity(const Report& report);

}  // namespace pchc::exporting
