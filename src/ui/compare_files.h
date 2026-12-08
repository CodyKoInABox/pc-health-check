// File handling for report comparison: loading saved reports and writing the result.
// Read-only on the inputs; the output goes only to the path the user (or --out) names.
#pragma once

#include <windows.h>

#include <string>

#include "core/compare/cli_args.h"
#include "core/compare/diff.h"
#include "core/model.h"
#include "core/result.h"

namespace pchc::ui {

// Reads and validates a JSON report. The error is a full sentence that names the file.
Result<Report> loadReportFile(const std::wstring& path);

// Loads both files and compares them (the engine puts them in time order).
Result<compare::Comparison> compareReportFiles(const std::wstring& firstPath, const std::wstring& secondPath);

// "C:\\Reports\\a.json" -> "a.json".
std::wstring fileNameOf(const std::wstring& path);

// Writes the comparison as HTML or text (text gets a byte-order mark, like the report exporter).
// Returns 0 or the Win32 error code.
DWORD writeComparisonFile(const std::wstring& path, const compare::Comparison& comparison, compare::OutputKind kind);

}  // namespace pchc::ui
