// "Save Report" / "Export as..." flow: common Save dialog, serialization, atomic write and
// user-facing error messages. Writes only to the path the user picks.
#pragma once

#include <windows.h>

#include <optional>

#include "core/export/report_export.h"
#include "core/model.h"

namespace pchc::ui {

using ReportFormat = exporting::ReportFormat;

// Shows the Save dialog and writes the report. `only` restricts the dialog to one format
// (the Export submenu); without it the user picks HTML, JSON or text in the file-type box,
// or by typing an extension. Returns true when a file was written.
bool saveReport(HWND owner, const Report& report, std::optional<ReportFormat> only = std::nullopt);

}  // namespace pchc::ui
