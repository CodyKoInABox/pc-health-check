#include "ui/stability_list.h"

#include <commctrl.h>

#include <cstdio>

#include "core/events/stability_view.h"
#include "ui/list_view.h"
#include "ui/status_icons.h"

namespace pchc::ui {
namespace {

// UTC unix milliseconds -> "2026-12-01 07:22:05" in the computer's time zone.
std::wstring localTime(std::int64_t unixMs) {
    const std::uint64_t ticks = static_cast<std::uint64_t>(unixMs) * 10000ull + 116444736000000000ull;
    FILETIME ft{static_cast<DWORD>(ticks & 0xFFFFFFFFu), static_cast<DWORD>(ticks >> 32)};
    SYSTEMTIME utc{}, local{};
    if (!FileTimeToSystemTime(&ft, &utc) || !SystemTimeToTzSpecificLocalTime(nullptr, &utc, &local)) return L"?";
    wchar_t buf[32];
    std::swprintf(buf, std::size(buf), L"%04u-%02u-%02u %02u:%02u:%02u", local.wYear, local.wMonth, local.wDay,
                  local.wHour, local.wMinute, local.wSecond);
    return buf;
}

constexpr const wchar_t kHint[] = L"Select an event to see what it means and the record it came from.";

}  // namespace

const wchar_t* stabilityDetailsHint() { return kHint; }

HWND createStabilityList(HWND parent, int id, int dpi) {
    return createReportList(parent, id,
                            {{L"Time (local)", 130}, {L"Type", 150}, {L"Source", 190}, {L"ID", 45}, {L"Details", 420}},
                            dpi);
}

void populateStabilityList(HWND list, const Report& report) {
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    for (const events::StabilityRow& r : events::stabilityRows(report))
        addRow(list, {r.timeUnixMs ? localTime(*r.timeUnixMs) : std::wstring(L"-"), r.type, r.source, r.eventId, r.details},
               statusIcon(r.status), r.component ? static_cast<LPARAM>(*r.component) : -1);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
}

std::wstring describeStabilityRow(const Report& report, LPARAM param) {
    if (param < 0 || static_cast<std::size_t>(param) >= report.components.size()) return kHint;
    return events::describeStabilityComponent(report.components[static_cast<std::size_t>(param)], localTime);
}

}  // namespace pchc::ui
