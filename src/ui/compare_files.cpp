#include "ui/compare_files.h"

#include "core/compare/compare_export.h"
#include "core/compare/report_reader.h"
#include "platform/file_read.h"
#include "platform/files.h"

namespace pchc::ui {

std::wstring fileNameOf(const std::wstring& path) {
    const std::size_t at = path.find_last_of(L"\\/");
    return at == std::wstring::npos ? path : path.substr(at + 1);
}

Result<Report> loadReportFile(const std::wstring& path) {
    const auto bytes = platform::readFileBytes(path, compare::kMaxReportBytes);
    if (!bytes) return Result<Report>::fail(L"\"" + path + L"\" could not be read: " + bytes.error());
    auto report = compare::readReportJson(*bytes);
    if (!report) return Result<Report>::fail(L"\"" + path + L"\" cannot be used for a comparison: " + report.error());
    return report;
}

Result<compare::Comparison> compareReportFiles(const std::wstring& firstPath, const std::wstring& secondPath) {
    const auto first = loadReportFile(firstPath);
    if (!first) return Result<compare::Comparison>::fail(first.error());
    const auto second = loadReportFile(secondPath);
    if (!second) return Result<compare::Comparison>::fail(second.error());
    return compare::compareReports(*first, fileNameOf(firstPath), *second, fileNameOf(secondPath));
}

DWORD writeComparisonFile(const std::wstring& path, const compare::Comparison& comparison, compare::OutputKind kind) {
    std::string bytes = kind == compare::OutputKind::Html ? compare::toHtml(comparison) : compare::toText(comparison);
    if (kind == compare::OutputKind::Text) bytes.insert(0, "\xEF\xBB\xBF");  // Old Notepad needs the BOM for UTF-8.
    return platform::writeFileAtomically(path, bytes);
}

}  // namespace pchc::ui
