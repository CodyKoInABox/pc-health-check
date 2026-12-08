#include "ui/report_save.h"

#include <commdlg.h>

#include <array>
#include <string>

#include "app/version.h"
#include "core/export/timefmt.h"
#include "platform/files.h"
#include "platform/win_error.h"

namespace pchc::ui {
namespace {

struct FormatInfo {
    ReportFormat format;
    const wchar_t* extension;  // Without the dot.
    const wchar_t* filterName;
    const wchar_t* filterPattern;
};

constexpr std::array<FormatInfo, 3> kFormats = {{
    {ReportFormat::Html, L"html", L"HTML report (*.html)", L"*.html;*.htm"},
    {ReportFormat::Json, L"json", L"JSON report for comparison (*.json)", L"*.json"},
    {ReportFormat::Text, L"txt", L"Text report (*.txt)", L"*.txt"},
}};

const FormatInfo& infoFor(ReportFormat f) {
    for (const FormatInfo& i : kFormats)
        if (i.format == f) return i;
    return kFormats[0];
}

bool endsWithNoCase(const std::wstring& s, std::wstring_view suffix) {
    if (s.size() < suffix.size()) return false;
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        wchar_t a = s[s.size() - suffix.size() + i], b = suffix[i];
        if (a >= L'A' && a <= L'Z') a = static_cast<wchar_t>(a - L'A' + L'a');
        if (a != b) return false;
    }
    return true;
}

// The extension the user typed wins over the file-type box, so "report.json" is always JSON.
std::optional<ReportFormat> formatFromPath(const std::wstring& path) {
    if (endsWithNoCase(path, L".json")) return ReportFormat::Json;
    if (endsWithNoCase(path, L".html") || endsWithNoCase(path, L".htm")) return ReportFormat::Html;
    if (endsWithNoCase(path, L".txt")) return ReportFormat::Text;
    return std::nullopt;
}

std::wstring buildFilter(std::optional<ReportFormat> only) {
    std::wstring filter;
    for (const FormatInfo& i : kFormats) {
        if (only && *only != i.format) continue;
        filter += i.filterName;
        filter.push_back(L'\0');
        filter += i.filterPattern;
        filter.push_back(L'\0');
    }
    filter.push_back(L'\0');  // Double terminator.
    return filter;
}

}  // namespace

bool saveReport(HWND owner, const Report& report, std::optional<ReportFormat> only) {
    const ReportFormat initial = only.value_or(ReportFormat::Html);

    SYSTEMTIME now;
    GetLocalTime(&now);
    const exporting::CivilTime local{now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond};

    std::array<wchar_t, 1024> file{};
    const std::wstring suggested = exporting::suggestedFileName(report.machineName, local, infoFor(initial).extension);
    suggested.copy(file.data(), file.size() - 1);

    const std::wstring filter = buildFilter(only);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter.c_str();
    ofn.nFilterIndex = 1;  // HTML is first in the full list; a single entry otherwise.
    ofn.lpstrFile = file.data();
    ofn.nMaxFile = static_cast<DWORD>(file.size());
    ofn.lpstrDefExt = infoFor(initial).extension;
    ofn.lpstrTitle = L"Save report";
    ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY |
                OFN_ENABLESIZING;
    if (!GetSaveFileNameW(&ofn)) return false;  // Cancelled (or dialog error: nothing to report to the user).

    std::wstring path = file.data();
    // Which format? The typed extension wins; otherwise the selected file type.
    ReportFormat format = ReportFormat::Html;
    if (only) {
        format = *only;
    } else if (const auto typed = formatFromPath(path)) {
        format = *typed;
    } else {
        format = kFormats[ofn.nFilterIndex - 1 < kFormats.size() ? ofn.nFilterIndex - 1 : 0].format;
        path += L".";
        path += infoFor(format).extension;
    }

    std::string bytes = exporting::exportReport(report, format);
    if (format == ReportFormat::Text) bytes.insert(0, "\xEF\xBB\xBF");  // BOM: old Notepad needs it for UTF-8.

    const DWORD error = platform::writeFileAtomically(path, bytes);
    if (error != 0) {
        const std::wstring message = L"The report could not be saved to:\n" + path + L"\n\n" +
                                     platform::win32ErrorMessage(error);
        MessageBoxW(owner, message.c_str(), PCHC_PRODUCT_WNAME, MB_OK | MB_ICONERROR);
        return false;
    }
    return true;
}

}  // namespace pchc::ui
