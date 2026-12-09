#include "ui/main_window.h"

#include <commctrl.h>
#include <objbase.h>
#include <uxtheme.h>

#include <algorithm>
#include <span>
#include <string>
#include <vector>

#include "app/resource_ids.h"
#include "app/version.h"
#include "collectors/registry.h"
#include "core/active/active_report.h"
#include "core/cpu/cpu_report.h"
#include "core/config/config_report.h"
#include "core/network/network_report.h"
#include "core/services/services_report.h"
#include "core/config/labels.h"
#include "core/devices/devices_view.h"
#include "core/export/report_export.h"
#include "core/format.h"
#include "core/gpu/labels.h"
#include "core/lifetime/lifetime_report.h"
#include "core/memory/memory_report.h"
#include "core/os/labels.h"
#include "core/overview/labels.h"
#include "core/power/labels.h"
#include "core/overview/system_overview.h"
#include "core/rules/rules.h"
#include "core/summary.h"
#include "platform/clipboard.h"
#include "platform/dpi.h"
#include "platform/elevation.h"
#include "platform/files.h"
#include "ui/app_icon.h"
#include "ui/list_view.h"
#include "ui/window_placement.h"
#include "ui/compare_files.h"
#include "ui/compare_window.h"
#include "ui/report_save.h"
#include "ui/active_tests_window.h"
#include "ui/devices_list.h"
#include "ui/stability_list.h"
#include "ui/status_icons.h"

namespace pchc::ui {
namespace {

constexpr wchar_t kWindowClass[] = L"PcHealthCheckMainWindow";
constexpr UINT WM_APP_PROGRESS = WM_APP + 1;
constexpr UINT WM_APP_FINISHED = WM_APP + 2;
constexpr int kProgressRange = 1000;

enum ControlId : int {
    kIdNav = 200,
    kIdStart,
    kIdCancel,
    kIdProgress,
    kIdStatus,
    kIdListBase = 300,
    kIdSections = 320,
    kIdDetails
};

// lParam of the Summary category rows: the Category index, or this for "All categories".
constexpr LPARAM kAllCategories = -1;
// lParam of a section header row in the Summary list: kSectionHeaderBase - section index.
// (Real findings use their non-negative index; placeholders use -1.)
constexpr LPARAM kSectionHeaderBase = -2;
constexpr bool isSectionHeader(LPARAM param) { return param <= kSectionHeaderBase; }
constexpr const wchar_t kOverviewHint[] =
    L"Select a part to see why it has this status and where the figure comes from. Double-click it (or press Enter) to open "
    L"its page.";
// lParam of an Overview row: (section << 16) | row; section headers use kSectionHeaderBase - section.
constexpr LPARAM overviewParam(std::size_t section, std::size_t row) { return static_cast<LPARAM>((section << 16) | row); }
constexpr const wchar_t kDetailsHint[] =
    L"Select a category to filter the lists, or an item to see what it means, what you can do and the evidence.";

// Navigation groups, in display order. Every page belongs to exactly one group; the order of
// the pages inside a group follows the Tab enum, and Overview is always first.
enum class NavGroup : int { Overview, Computer, Health, kCount };
const wchar_t* const kNavGroupTitles[] = {L"Results", L"This computer", L"Health and security"};
const NavGroup kNavGroupOf[] = {
    NavGroup::Overview,  // Health summary
    NavGroup::Overview,  // What you can do
    NavGroup::Overview,  // Overview
    NavGroup::Overview,  // Summary
    NavGroup::Computer,  // System
    NavGroup::Overview,  // Findings
    NavGroup::Computer,  // Processor
    NavGroup::Computer,  // Memory
    NavGroup::Computer,  // Hardware
    NavGroup::Computer,  // Storage
    NavGroup::Computer,  // GPU
    NavGroup::Computer,  // Power
    NavGroup::Computer,  // Devices
    NavGroup::Computer,  // Network
    NavGroup::Computer,  // Lifetime
    NavGroup::Health,    // Stability
    NavGroup::Health,    // Windows & Security
    NavGroup::Health,    // Configuration
    NavGroup::Health,    // Services
    NavGroup::Overview,  // Log
};

const wchar_t* const kTabTitles[] = {L"Health summary", L"What you can do", L"Overview", L"By category", L"System",  L"All findings", L"Processor", L"Memory",    L"Hardware", L"Storage",
                                     L"GPU",     L"Power",   L"Devices",  L"Network", L"Uptime && lifetime", L"Stability", L"Windows && Security", L"Configuration", L"Services", L"Scan log"};

HWND createChild(HWND parent, DWORD exStyle, const wchar_t* cls, const wchar_t* text, DWORD style, int id) {
    return CreateWindowExW(exStyle, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, parent,
                           reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
}

// Run outcomes share the status icons. A collector that failed needs attention but is not a
// finding about the PC, so it gets the yellow indicator, never the red "confirmed problem".
Status outcomeStatus(RunOutcome o) {
    switch (o) {
        case RunOutcome::Completed: return Status::Ok;
        case RunOutcome::Failed: return Status::Possible;
        case RunOutcome::Partial:
        case RunOutcome::Skipped:
        case RunOutcome::Cancelled: return Status::Unavailable;
    }
    return Status::Unavailable;
}

}  // namespace

MainWindow::~MainWindow() {
    // Normally the worker is already joined (WM_CLOSE waits for it); this is a safety net.
    cancel_ = true;
    worker_.join();
    if (font_) DeleteObject(font_);
    if (boldFont_) DeleteObject(boldFont_);
    if (icons_) ImageList_Destroy(icons_);
}

bool MainWindow::create(HINSTANCE instance, int showCmd, const std::wstring& savedReport) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &MainWindow::wndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    ui::setClassIcons(wc, instance);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAINMENU);
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) return false;

    dpi_ = platform::windowDpi(nullptr);  // Monitor of the first window; corrected after creation.
    elevated_ = platform::isProcessElevated();

    std::wstring title = PCHC_PRODUCT_WNAME L" " PCHC_VERSION_WSTRING;
    if (elevated_) title += L" (Administrator)";
    hwnd_ = CreateWindowExW(0, kWindowClass, title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                            CW_USEDEFAULT, scale(1080), scale(660), nullptr, nullptr, instance, this);
    if (!hwnd_) return false;
    if (const int actual = platform::windowDpi(hwnd_); actual != dpi_) {
        RECT rc;
        GetWindowRect(hwnd_, &rc);
        rc.right = rc.left + MulDiv(rc.right - rc.left, actual, dpi_);
        rc.bottom = rc.top + MulDiv(rc.bottom - rc.top, actual, dpi_);
        applyDpi(actual, &rc);
    }
    fitToWorkArea(hwnd_);
    ShowWindow(hwnd_, showCmd);
    UpdateWindow(hwnd_);
    if (!savedReport.empty()) viewSavedReport(savedReport);
    return true;
}

LRESULT CALLBACK MainWindow::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->hwnd_ = hwnd;
        platform::enableNonClientDpiScaling(hwnd);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MainWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: createChildren(); return 0;
        case WM_SETFOCUS:
            if (nav_) SetFocus(nav_);
            return 0;
        case WM_SIZE:
            SendMessageW(statusBar_, WM_SIZE, 0, 0);
            layout();
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd_, &ps);
            paintStrip(dc);
            EndPaint(hwnd_, &ps);
            return 0;
        }
        case WM_DPICHANGED: applyDpi(HIWORD(wp), reinterpret_cast<const RECT*>(lp)); return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize = {scale(820), scale(480)};
            return 0;
        }
        case WM_NOTIFY: {
            const auto* hdr = reinterpret_cast<const NMHDR*>(lp);
            if (hdr->hwndFrom == nav_ && hdr->code == TVN_SELCHANGEDW) onNavSelectionChanged(reinterpret_cast<const NMTREEVIEWW*>(lp)->itemNew.hItem);
            if (hdr->hwndFrom == lists_[kOverview] && hdr->code == LVN_ITEMACTIVATE)
                openOverviewRow(reinterpret_cast<const NMITEMACTIVATE*>(lp)->iItem);
            if (hdr->code == LVN_ITEMACTIVATE)
                if (const guide::SheetRow* r = sheetRow(hdr->hwndFrom, reinterpret_cast<const NMITEMACTIVATE*>(lp)->iItem); r && r->target)
                    showTab(tabForTarget(*r->target));
            if ((hdr->hwndFrom == sections_ || hdr->hwndFrom == lists_[kDevices] || hdr->hwndFrom == lists_[kOverview] || sheetFor(hdr->hwndFrom)) &&
                hdr->code == NM_CUSTOMDRAW)
                return onCustomDrawSections(reinterpret_cast<NMLVCUSTOMDRAW*>(lp));
            if (hdr->code == LVN_ITEMCHANGED) {
                const auto* nm = reinterpret_cast<const NMLISTVIEW*>(lp);
                if ((nm->uChanged & LVIF_STATE) && (nm->uNewState & LVIS_SELECTED))
                    onSelectionChanged(hdr->hwndFrom, nm->iItem);
            }
            return 0;
        }
        case WM_CTLCOLORSTATIC: {  // A read-only edit control is gray by default; keep the details pane white.
            if (reinterpret_cast<HWND>(lp) == details_) {
                SetBkColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOW));
                SetTextColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOWTEXT));
                return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
            }
            return DefWindowProcW(hwnd_, msg, wp, lp);
        }
        case WM_COMMAND: onCommand(LOWORD(wp)); return 0;
        case WM_APP_PROGRESS: onProgress(); return 0;
        case WM_APP_FINISHED: onFinished(); return 0;
        case WM_CLOSE:
            if (running_) {  // Let the worker stop cleanly; close once it reports back.
                closeWhenDone_ = true;
                cancelDiagnosis();
                return 0;
            }
            DestroyWindow(hwnd_);
            return 0;
        case WM_DESTROY: PostQuitMessage(0); return 0;
        default: return DefWindowProcW(hwnd_, msg, wp, lp);
    }
}

void MainWindow::createChildren() {
    font_ = platform::createMessageFont(dpi_);
    boldFont_ = platform::createMessageFont(dpi_, true);

    buildNavigation();

    // Overview: one line per part, CPU-Z style; section headers are drawn like the Summary's.
    lists_[kOverview] = createReportList(hwnd_, kIdListBase + static_cast<int>(kOverview),
                                         {{L"Item", 190}, {L"Value", 520}, {L"Status", 170}}, dpi_);
    ListView_SetExtendedListViewStyleEx(lists_[kOverview], LVS_EX_GRIDLINES, 0);
    // Health summary: the verdict and the top issues in everyday words, laid out like the Overview.
    lists_[kHealth] = createReportList(hwnd_, kIdListBase + static_cast<int>(kHealth),
                                       {{L"What", 290}, {L"In plain words", 450}, {L"Status", 130}}, dpi_);
    ListView_SetExtendedListViewStyleEx(lists_[kHealth], LVS_EX_GRIDLINES, 0);
    // What you can do: manual tips picked from the findings; the app never applies them.
    lists_[kTips] = createReportList(hwnd_, kIdListBase + static_cast<int>(kTips),
                                     {{L"Tip", 320}, {L"Why", 410}, {L"Difficulty", 140}}, dpi_);
    ListView_SetExtendedListViewStyleEx(lists_[kTips], LVS_EX_GRIDLINES, 0);
    lists_[kSummary] = createReportList(hwnd_, kIdListBase + static_cast<int>(kSummary),
                                        {{L"Category", 130}, {L"Overview", 250}}, dpi_);
    sections_ = createReportList(hwnd_, kIdSections, {{L"Item", 400}, {L"Category", 100}}, dpi_);
    ListView_SetExtendedListViewStyleEx(sections_, LVS_EX_GRIDLINES, 0);  // Group view reads better without.
    lists_[kFindings] = createReportList(
        hwnd_, kIdListBase + static_cast<int>(kFindings),
        {{L"Status", 130}, {L"Category", 100}, {L"Subject", 170}, {L"Finding", 300}}, dpi_);
    // The System tab's values include the reason for anything unavailable, so Value gets the width.
    // Adapter names are long ("NVIDIA GeForce RTX 4070 Ti SUPER"), so the GPU tab's first column is wider.
    lists_[kGpu] = createReportList(hwnd_, kIdListBase + static_cast<int>(kGpu),
                                    {{L"Adapter", 175}, {L"Property", 165}, {L"Value", 245}, {L"Source", 140}}, dpi_);
    for (int t : {kSystem, kProcessor, kMemory}) {
        lists_[t] = createReportList(hwnd_, kIdListBase + static_cast<int>(t),
                                     {{L"Component", 110}, {L"Property", 165}, {L"Value", 270}, {L"Source", 150}}, dpi_);
    }
    lists_[kDevices] = createDevicesList(hwnd_, kIdListBase + static_cast<int>(kDevices), dpi_);
    lists_[kStability] = createStabilityList(hwnd_, kIdListBase + static_cast<int>(kStability), dpi_);
    // Windows & Security values carry long reasons ("requires administrator"...), so Value is wider.
    lists_[kOsSecurity] = createReportList(hwnd_, kIdListBase + static_cast<int>(kOsSecurity),
                                           {{L"Area", 150}, {L"Property", 185}, {L"Value", 260}, {L"Source", 150}}, dpi_);
    // Startup entries are full command lines, so the Configuration tab's Value column is the widest.
    lists_[kConfig] = createReportList(hwnd_, kIdListBase + static_cast<int>(kConfig),
                                       {{L"Area", 160}, {L"Property", 190}, {L"Value", 330}, {L"Source", 150}}, dpi_);
    // Service names and exit code texts are long, and the Source column is not needed to read them.
    lists_[kServices] = createReportList(hwnd_, kIdListBase + static_cast<int>(kServices),
                                         {{L"Service", 190}, {L"Property", 200}, {L"Value", 330}, {L"Source", 130}}, dpi_);
    // Adapter names and the "Share of packets in error" style labels need room; Source is the API read.
    lists_[kNetwork] = createReportList(hwnd_, kIdListBase + static_cast<int>(kNetwork),
                                        {{L"Adapter", 190}, {L"Property", 220}, {L"Value", 300}, {L"Source", 150}}, dpi_);
    // Lifetime values carry long notes ("Only since 2026-09-10, where the System log begins...").
    lists_[kLifetime] = createReportList(hwnd_, kIdListBase + static_cast<int>(kLifetime),
                                         {{L"Item", 190}, {L"Property", 210}, {L"Value", 330}, {L"Source", 220}}, dpi_);
    for (int t : {kHardware, kStorage}) {
        lists_[t] = createReportList(hwnd_, kIdListBase + static_cast<int>(t),
                                     {{L"Component", 160}, {L"Property", 160}, {L"Value", 170}, {L"Source", 190}},
                                     dpi_);
    }
    // The Power tab's labels are long ("Processor maximum state, battery"), so Property gets the width.
    lists_[kPower] = createReportList(hwnd_, kIdListBase + static_cast<int>(kPower),
                                      {{L"Component", 150}, {L"Property", 230}, {L"Value", 200}, {L"Source", 240}}, dpi_);
    lists_[kLog] = createReportList(hwnd_, kIdListBase + static_cast<int>(kLog),
                                    {{L"Collector", 220}, {L"Outcome", 90}, {L"Time (ms)", 70}, {L"Details", 320}},
                                    dpi_);

    details_ = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", kDetailsHint,
                               WS_CHILD | WS_VISIBLE | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
                               0, 0, 0, 0, hwnd_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kIdDetails)),
                               GetModuleHandleW(nullptr), nullptr);
    updateIcons();

    progress_ = createChild(hwnd_, 0, PROGRESS_CLASSW, L"", PBS_SMOOTH, kIdProgress);
    SendMessageW(progress_, PBM_SETRANGE32, 0, kProgressRange);
    startButton_ = createChild(hwnd_, 0, WC_BUTTONW, L"&Start Diagnosis", WS_TABSTOP | BS_DEFPUSHBUTTON, kIdStart);
    cancelButton_ = createChild(hwnd_, 0, WC_BUTTONW, L"&Cancel", WS_TABSTOP | WS_DISABLED, kIdCancel);
    statusBar_ = createChild(hwnd_, 0, STATUSCLASSNAMEW, L"", SBARS_SIZEGRIP, kIdStatus);

    layoutStatusBar();
    showAccessLevel(elevated_, false);
    SendMessageW(statusBar_, SB_SETTEXTW, 2, reinterpret_cast<LPARAM>(L"Version " PCHC_VERSION_WSTRING));
    setStatus(L"Ready. Press Start Diagnosis (F5) to begin a read-only check-up.");

    updateFonts();

    if (elevated_) EnableMenuItem(GetMenu(hwnd_), IDM_TOOLS_ELEVATE, MF_BYCOMMAND | MF_GRAYED);
    populateSummary(nullptr);
    populateOverview(nullptr);
    populateGuide(nullptr);
    showTab(kHealth);
}

void MainWindow::updateFonts() {
    EnumChildWindows(
        hwnd_,
        [](HWND child, LPARAM font) -> BOOL {
            SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(font), TRUE);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(font_));
}

void MainWindow::updateIcons() {
    HIMAGELIST fresh = createStatusImageList(dpi_);
    for (int t : {kHealth, kTips, kOverview, kSummary, kFindings, kDevices, kStability, kLog}) ListView_SetImageList(lists_[t], fresh, LVSIL_SMALL);
    ListView_SetImageList(sections_, fresh, LVSIL_SMALL);
    if (icons_) ImageList_Destroy(icons_);
    icons_ = fresh;
}

void MainWindow::layoutStatusBar() {
    const int parts[] = {scale(430), scale(620), -1};
    SendMessageW(statusBar_, SB_SETPARTS, 3, reinterpret_cast<LPARAM>(parts));
}

namespace {

std::wstring buildDescription() {
#if defined(_MSC_VER)
    return L"Microsoft Visual C++ " + std::to_wstring(_MSC_VER / 100) + L"." + std::to_wstring(_MSC_VER % 100) + L", 64-bit";
#elif defined(__GNUC__)
    return L"MinGW-w64 GCC " + std::to_wstring(__GNUC__) + L"." + std::to_wstring(__GNUC_MINOR__) + L", 64-bit";
#else
    return L"unknown compiler";
#endif
}

}  // namespace

void MainWindow::showAbout() {
    const std::wstring text =
        PCHC_PRODUCT_WNAME L" " PCHC_VERSION_WSTRING
        L"\n\nPortable health check-up for Windows. It only reads system information and changes nothing on this PC; "
        L"it makes no network connections and needs no account. The optional active tests are clearly labeled and "
        L"start only when you ask.\n\n"
        L"Results are confirmed problems, possible problems or data that could not be verified. Nothing is guessed.\n\n"
        L"Copyright (C) CodyKoInABox\nLicense: GPL-3.0-or-later\nBuilt with " +
        buildDescription();
    MSGBOXPARAMSW box{};
    box.cbSize = sizeof(box);
    box.hwndOwner = hwnd_;
    box.hInstance = GetModuleHandleW(nullptr);
    box.lpszText = text.c_str();
    box.lpszCaption = L"About " PCHC_PRODUCT_WNAME;
    box.dwStyle = MB_OK | MB_USERICON;
    box.lpszIcon = MAKEINTRESOURCEW(IDI_APPICON);
    MessageBoxIndirectW(&box);
}

// Called when the window moves to a monitor with a different DPI (and once at start-up if
// the first guess was wrong). `suggested` is the window rectangle Windows proposes.
void MainWindow::applyDpi(int dpi, const RECT* suggested) {
    if (dpi <= 0) return;
    const int oldDpi = dpi_;
    dpi_ = dpi;

    HFONT oldFont = font_;
    HFONT oldBold = boldFont_;
    font_ = platform::createMessageFont(dpi_);
    boldFont_ = platform::createMessageFont(dpi_, true);
    updateFonts();
    if (oldFont) DeleteObject(oldFont);
    if (oldBold) DeleteObject(oldBold);

    const auto rescaleColumns = [&](HWND list) {
        HWND header = ListView_GetHeader(list);
        for (int i = 0, n = Header_GetItemCount(header); i < n; ++i)
            ListView_SetColumnWidth(list, i, MulDiv(ListView_GetColumnWidth(list, i), dpi_, oldDpi));
    };
    for (HWND list : lists_) rescaleColumns(list);
    rescaleColumns(sections_);
    layoutStatusBar();
    updateIcons();
    if (suggested)
        SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                     suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
    layout();
}

void MainWindow::layout() {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    RECT strip{0, 0, rc.right, stripHeight()};
    InvalidateRect(hwnd_, &strip, FALSE);
    RECT sb;
    GetWindowRect(statusBar_, &sb);
    const int statusH = sb.bottom - sb.top;
    const int margin = scale(7);
    const int buttonW = scale(110);
    const int buttonH = scale(23);
    const int progressH = scale(18);
    const int gap = scale(6);

    const int bottomY = rc.bottom - statusH - margin - buttonH;
    const int width = rc.right - 2 * margin;

    HDWP dwp = BeginDeferWindowPos(7 + kTabCount);
    const int tabTop = stripHeight() + margin;
    const int tabH = bottomY - margin - tabTop + scale(2);
    const int navW = scale(176);
    dwp = DeferWindowPos(dwp, nav_, nullptr, margin, tabTop, navW, tabH, SWP_NOZORDER);

    const RECT page{margin + navW + margin, tabTop, margin + width, tabTop + tabH};
    const int pageW = page.right - page.left;
    const int pageH = page.bottom - page.top;

    // Some tabs share a details pane along the bottom.
    const int tab = currentTab_;
    const bool hasDetails = tabHasDetails(tab);
    const int detailsH = hasDetails ? std::clamp(pageH * 3 / 10, scale(90), scale(220)) : 0;
    const int paneGap = hasDetails ? scale(6) : 0;
    const int topH = pageH - detailsH - paneGap;

    const int summaryW = std::clamp(pageW * 42 / 100, scale(300), scale(460));
    const int sectionsX = page.left + summaryW + scale(6);
    const int sectionsW = pageW - summaryW - scale(6);
    for (int i = 0; i < kTabCount; ++i) {
        int w = pageW, h = hasDetails && i == tab ? topH : pageH;
        if (i == kSummary && tab == kSummary) w = summaryW;
        dwp = DeferWindowPos(dwp, lists_[i], HWND_TOP, page.left, page.top, w, h, 0);
    }
    dwp = DeferWindowPos(dwp, sections_, HWND_TOP, sectionsX, page.top, sectionsW, topH, 0);
    dwp = DeferWindowPos(dwp, details_, HWND_TOP, page.left, page.top + topH + paneGap, pageW, detailsH, 0);

    const int cancelX = rc.right - margin - buttonW;
    const int startX = cancelX - gap - buttonW;
    dwp = DeferWindowPos(dwp, progress_, nullptr, margin, bottomY + (buttonH - progressH) / 2,
                         startX - gap - margin, progressH, SWP_NOZORDER);
    dwp = DeferWindowPos(dwp, startButton_, nullptr, startX, bottomY, buttonW, buttonH, SWP_NOZORDER);
    dwp = DeferWindowPos(dwp, cancelButton_, nullptr, cancelX, bottomY, buttonW, buttonH, SWP_NOZORDER);
    EndDeferWindowPos(dwp);

    // The grouped list has one wide text column; the category column keeps its width.
    const int catW = scale(100);
    const int textW = sectionsW - catW - GetSystemMetrics(SM_CXVSCROLL) - scale(8);
    if (textW > scale(120)) ListView_SetColumnWidth(sections_, 0, textW);
}

// The header strip: one headline with the overall state on the left, counters on the right.
// No score is computed: it only restates counts of findings.
void MainWindow::paintStrip(HDC dc) {
    RECT rc;
    GetClientRect(hwnd_, &rc);
    const RECT strip{0, 0, rc.right, stripHeight()};
    FillRect(dc, &strip, GetSysColorBrush(COLOR_WINDOW));
    const RECT line{0, strip.bottom - 1, strip.right, strip.bottom};
    FillRect(dc, &line, GetSysColorBrush(COLOR_3DLIGHT));

    int iconW = 0, iconH = 0;
    if (icons_) ImageList_GetIconSize(icons_, &iconW, &iconH);
    const int iconY = (strip.bottom - 1 - iconH) / 2;
    const int pad = scale(10);
    SetBkMode(dc, TRANSPARENT);

    // Counters, right to left.
    int right = strip.right - pad;
    if (strip_.hasReport) {
        SelectObject(dc, font_);
        struct Counter {
            Status status;
            std::size_t n;
            const wchar_t* one;
            const wchar_t* many;
        };
        const Counter counters[] = {{Status::Ok, strip_.ok, L"OK", L"OK"},
                                    {Status::Unavailable, strip_.unavailable, L"not verified", L"not verified"},
                                    {Status::Possible, strip_.possible, L"possible", L"possible"},
                                    {Status::Confirmed, strip_.confirmed, L"problem", L"problems"}};
        for (const Counter& c : counters) {
            const std::wstring text = std::to_wstring(c.n) + L" " + (c.n == 1 ? c.one : c.many);
            SIZE size{};
            GetTextExtentPoint32W(dc, text.c_str(), static_cast<int>(text.size()), &size);
            right -= size.cx;
            SetTextColor(dc, GetSysColor(c.n ? COLOR_WINDOWTEXT : COLOR_GRAYTEXT));
            TextOutW(dc, right, (strip.bottom - 1 - size.cy) / 2, text.c_str(), static_cast<int>(text.size()));
            right -= scale(4) + iconW;
            if (icons_) ImageList_Draw(icons_, statusIcon(c.status), dc, right, iconY, ILD_NORMAL);
            right -= pad;
        }
    }

    // Headline.
    Status headStatus = Status::Unavailable;
    std::wstring head = L"Ready. Start a diagnosis to check this PC.";
    if (running_) {
        headStatus = Status::Info;
        head = L"Diagnosis in progress...";
    } else if (strip_.hasReport) {
        const auto plural = [](std::size_t n, const wchar_t* one, const wchar_t* many) {
            return std::to_wstring(n) + L" " + (n == 1 ? one : many);
        };
        if (strip_.confirmed) {
            headStatus = Status::Confirmed;
            head = plural(strip_.confirmed, L"confirmed problem found", L"confirmed problems found");
        } else if (strip_.possible) {
            headStatus = Status::Possible;
            head = plural(strip_.possible, L"possible problem found", L"possible problems found");
        } else if (strip_.ok == 0 && strip_.unavailable == 0) {
            head = L"No results yet: no checks are available in this build.";
        } else if (strip_.unavailable) {
            head = L"No problems found; " + plural(strip_.unavailable, L"item", L"items") + L" could not be verified.";
            headStatus = Status::Info;
        } else {
            headStatus = Status::Ok;
            head = L"No problems found.";
        }
    }
    if (icons_) ImageList_Draw(icons_, statusIcon(headStatus), dc, pad, iconY, ILD_NORMAL);
    SelectObject(dc, boldFont_);
    SetTextColor(dc, GetSysColor(COLOR_WINDOWTEXT));
    SIZE size{};
    GetTextExtentPoint32W(dc, head.c_str(), static_cast<int>(head.size()), &size);
    RECT textRc{pad + iconW + scale(6), 0, std::max(right, pad + iconW + scale(6)), strip.bottom - 1};
    DrawTextW(dc, head.c_str(), static_cast<int>(head.size()), &textRc,
              DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
}

// The pages are listed in a tree on the left (the Explorer/Device Manager pattern of Windows 7)
// instead of a tab strip: 14 tabs no longer fit in a row, a tree scales to more pages, and its
// keyboard model (arrows, Home/End, type-ahead) comes for free. Group nodes are always expanded.
void MainWindow::buildNavigation() {
    static_assert(sizeof(kTabTitles) / sizeof(kTabTitles[0]) == kTabCount, "every page needs a title");
    static_assert(sizeof(kNavGroupOf) / sizeof(kNavGroupOf[0]) == kTabCount, "give every page a navigation group (kNavGroupOf)");
    nav_ = createChild(hwnd_, WS_EX_CLIENTEDGE, WC_TREEVIEWW, L"",
                       WS_CLIPSIBLINGS | WS_TABSTOP | TVS_HASBUTTONS | TVS_SHOWSELALWAYS | TVS_FULLROWSELECT | TVS_NOHSCROLL |
                           TVS_DISABLEDRAGDROP,
                       kIdNav);
    SetWindowTheme(nav_, L"Explorer", nullptr);
    TreeView_SetExtendedStyle(nav_, TVS_EX_DOUBLEBUFFER | TVS_EX_FADEINOUTEXPANDOS, TVS_EX_DOUBLEBUFFER | TVS_EX_FADEINOUTEXPANDOS);
    HTREEITEM groups[static_cast<int>(NavGroup::kCount)] = {};
    for (int g = 0; g < static_cast<int>(NavGroup::kCount); ++g) {
        TVINSERTSTRUCTW ins{};
        ins.hParent = TVI_ROOT;
        ins.hInsertAfter = TVI_LAST;
        ins.item.mask = TVIF_TEXT | TVIF_PARAM | TVIF_STATE;
        ins.item.pszText = const_cast<wchar_t*>(kNavGroupTitles[g]);
        ins.item.lParam = -1 - g;  // Negative: a group, not a page.
        ins.item.state = TVIS_EXPANDED | TVIS_BOLD;
        ins.item.stateMask = TVIS_EXPANDED | TVIS_BOLD;
        groups[g] = TreeView_InsertItem(nav_, &ins);
    }
    for (int i = 0; i < kTabCount; ++i) {
        std::wstring title = kTabTitles[i];
        for (std::size_t at; (at = title.find(L"&&")) != std::wstring::npos;) title.replace(at, 2, L"&");
        TVINSERTSTRUCTW ins{};
        ins.hParent = groups[static_cast<int>(kNavGroupOf[i])];
        ins.hInsertAfter = TVI_LAST;
        ins.item.mask = TVIF_TEXT | TVIF_PARAM;
        ins.item.pszText = title.data();
        ins.item.lParam = i;
        navItems_[static_cast<std::size_t>(i)] = TreeView_InsertItem(nav_, &ins);
    }
}

// Clicking or arrowing onto a group heading shows its first page, so the tree never points at nothing.
void MainWindow::onNavSelectionChanged(HTREEITEM item) {
    if (navSyncing_ || !item) return;
    TVITEMW tv{};
    tv.mask = TVIF_PARAM;
    tv.hItem = item;
    if (!TreeView_GetItem(nav_, &tv)) return;
    if (tv.lParam >= 0) {
        showTab(static_cast<int>(tv.lParam));
        return;
    }
    const auto group = static_cast<NavGroup>(-1 - tv.lParam);
    for (int i = 0; i < kTabCount; ++i)
        if (kNavGroupOf[i] == group) {
            showTab(i);
            return;
        }
}

// Pages in the order the tree shows them (group by group), so Ctrl+Tab walks down the tree.
void MainWindow::stepPage(int direction) {
    std::vector<int> order;
    for (int g = 0; g < static_cast<int>(NavGroup::kCount); ++g)
        for (int i = 0; i < kTabCount; ++i)
            if (static_cast<int>(kNavGroupOf[i]) == g) order.push_back(i);
    const auto it = std::find(order.begin(), order.end(), currentTab_);
    const int at = it == order.end() ? 0 : static_cast<int>(it - order.begin());
    const int n = static_cast<int>(order.size());
    showTab(order[static_cast<std::size_t>((at + direction + n) % n)]);
}

void MainWindow::toggleNavFocus() {
    if (GetFocus() == nav_) SetFocus(lists_[currentTab_]);
    else SetFocus(nav_);
}

void MainWindow::showTab(int tab) {
    currentTab_ = tab;
    const bool leavingHintTab = (tab != kStability && IsWindowVisible(lists_[kStability])) ||
                                (tab != kDevices && IsWindowVisible(lists_[kDevices])) ||
                                (tab != kOverview && IsWindowVisible(lists_[kOverview])) ||
                                (tab != kHealth && IsWindowVisible(lists_[kHealth])) ||
                                (tab != kTips && IsWindowVisible(lists_[kTips]));
    for (int i = 0; i < kTabCount; ++i) ShowWindow(lists_[i], i == tab ? SW_SHOW : SW_HIDE);
    ShowWindow(sections_, tab == kSummary ? SW_SHOW : SW_HIDE);
    ShowWindow(details_, tabHasDetails(tab) ? SW_SHOW : SW_HIDE);
    if (tab == kOverview) showDetails(kOverviewHint);
    else if (const guide::Sheet* sheet = sheetFor(lists_[tab])) showDetails(sheet->hint);
    else if (tab == kStability) showDetails(stabilityDetailsHint());
    else if (tab == kDevices) showDetails(report_ ? describeDevicesRow(*report_, -1) : std::wstring(devicesDetailsHint()));
    else if (leavingHintTab) showDetails(kDetailsHint);
    if (HTREEITEM item = navItems_[static_cast<std::size_t>(tab)]; item && TreeView_GetSelection(nav_) != item) {
        navSyncing_ = true;
        TreeView_SelectItem(nav_, item);
        navSyncing_ = false;
    }
    layout();
}

void MainWindow::onCommand(int id) {
    switch (id) {
        case kIdStart:
        case IDM_TOOLS_START: startDiagnosis(); break;
        case kIdCancel:
        case IDM_TOOLS_CANCEL: cancelDiagnosis(); break;
        case IDM_TOOLS_ELEVATE: restartElevated(); break;
        case IDM_TOOLS_ACTIVE_TESTS: openActiveTests(); break;
        case IDM_VIEW_NEXT_PAGE: stepPage(1); break;
        case IDM_VIEW_PREVIOUS_PAGE: stepPage(-1); break;
        case IDM_VIEW_FOCUS_NAV: toggleNavFocus(); break;
        case IDM_FILE_EXIT: PostMessageW(hwnd_, WM_CLOSE, 0, 0); break;
        case IDM_HELP_ABOUT: showAbout(); break;
        case IDM_HELP_STATUS_WORDS:
            MessageBoxW(hwnd_, guide::statusLegend().c_str(), L"What the status words mean", MB_OK | MB_ICONINFORMATION);
            break;
        case IDM_FILE_SAVE:
            if (report_ && !running_) saveReport(hwnd_, *report_);
            break;
        case IDM_FILE_EXPORT_HTML:
            if (report_ && !running_) saveReport(hwnd_, *report_, ReportFormat::Html);
            break;
        case IDM_FILE_EXPORT_JSON:
            if (report_ && !running_) saveReport(hwnd_, *report_, ReportFormat::Json);
            break;
        case IDM_FILE_EXPORT_TEXT:
            if (report_ && !running_) saveReport(hwnd_, *report_, ReportFormat::Text);
            break;
        case IDM_FILE_COMPARE: compareReportsFromDialogs(hwnd_); break;
        case IDM_FILE_VIEW_SAVED: viewSavedReportFromDialog(); break;
        case IDM_FILE_COMPARE_CURRENT:
            if (report_ && !running_) compareWithCurrent(hwnd_, *report_);
            break;
        case IDM_FILE_COPY_TEXT:
            if (report_ && !running_ &&
                !platform::setClipboardText(hwnd_, exporting::exportReport(*report_, exporting::ReportFormat::Text)))
                MessageBoxW(hwnd_, L"The report could not be copied to the clipboard.", PCHC_PRODUCT_WNAME,
                            MB_OK | MB_ICONWARNING);
            break;
        default: break;
    }
}

void MainWindow::startDiagnosis() {
    if (running_) return;
    worker_.join();

    cancel_ = false;
    progressPosted_ = false;
    for (HWND list : lists_) ListView_DeleteAllItems(list);
    report_.reset();
    stopViewingSaved();
    populateSummary(nullptr);  // Back to "Not checked" and an empty header strip.
    populateOverview(nullptr);
    populateGuide(nullptr);
    SendMessageW(progress_, PBM_SETPOS, 0, 0);
    setRunning(true);
    setStatus(L"Starting diagnosis...");

    const RunOptions options{
        .elevated = elevated_, .toolVersion = PCHC_VERSION_WSTRING, .machineName = platform::computerName()};
    auto collectors = std::make_shared<std::vector<std::unique_ptr<Collector>>>(createCollectors());
    const bool started = worker_.start([this, options, collectors] {
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::vector<Collector*> raw;
        raw.reserve(collectors->size());
        for (auto& c : *collectors) raw.push_back(c.get());

        Report report = runDiagnosis(std::span<Collector* const>(raw), options, cancel_,
                                     [this](const ProgressUpdate& u) {
                                         {
                                             platform::ScopedLock lock(mutex_);
                                             latest_ = u;
                                         }
                                         if (!progressPosted_.exchange(true))
                                             PostMessageW(hwnd_, WM_APP_PROGRESS, 0, 0);
                                     });
        rules::applyRules(report);  // Facts -> findings; pure, so it is safe on the worker thread.
        collectors->clear();  // Release collector resources on the thread that used them.
        if (SUCCEEDED(com)) CoUninitialize();
        {
            platform::ScopedLock lock(mutex_);
            result_ = std::make_unique<Report>(std::move(report));
        }
        PostMessageW(hwnd_, WM_APP_FINISHED, 0, 0);
    });
    if (!started) {
        setRunning(false);
        setStatus(L"Could not start the diagnosis thread.");
    }
}

void MainWindow::cancelDiagnosis() {
    if (!running_) return;
    cancel_ = true;
    EnableWindow(cancelButton_, FALSE);
    setStatus(L"Cancelling... waiting for the current step to finish.");
}

void MainWindow::restartElevated() {
    if (running_) {
        MessageBoxW(hwnd_, L"Please wait for the diagnosis to finish or cancel it first.", PCHC_PRODUCT_WNAME,
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    switch (platform::relaunchElevated(hwnd_)) {
        case platform::RelaunchResult::Started: DestroyWindow(hwnd_); break;
        case platform::RelaunchResult::Declined: break;  // User said no at the UAC prompt.
        case platform::RelaunchResult::Failed:
            MessageBoxW(hwnd_, L"Could not restart with administrator rights.", PCHC_PRODUCT_WNAME,
                        MB_OK | MB_ICONWARNING);
            break;
    }
}

// Opt-in active tests: a separate window, never part of the check-up. Their results join the
// current report (or a report of their own when no check-up ran yet), labelled "Active test".
void MainWindow::openActiveTests() {
    if (running_) return;
    std::vector<ActiveTestResult> fresh = runActiveTestsWindow(hwnd_, elevated_, dpi_);
    if (fresh.empty()) return;
    if (!viewingSaved_.empty()) {  // These results belong to this PC, never to the saved report on screen.
        report_.reset();
        stopViewingSaved();
    }
    for (ActiveTestResult& r : fresh) {
        std::erase_if(activeResults_, [&](const ActiveTestResult& old) { return old.first.id == r.first.id; });
        activeResults_.push_back(std::move(r));
    }
    if (!report_) {
        report_ = std::make_unique<Report>();
        report_->toolVersion = PCHC_VERSION_WSTRING;
        report_->machineName = platform::computerName();
        report_->elevated = elevated_;
        FILETIME ft;
        GetSystemTimeAsFileTime(&ft);
        const auto ticks = (static_cast<std::int64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
        report_->startedUnixMs = report_->finishedUnixMs = ticks / 10000 - 11644473600000LL;
    }
    mergeActiveResults(*report_);
    for (HWND list : lists_) ListView_DeleteAllItems(list);
    populate(*report_);
    updateSaveMenu();
    setStatus(L"Active test results added to the report (marked \"Active test\").");
}

void MainWindow::viewSavedReport(const std::wstring& path) {
    if (running_) {
        MessageBoxW(hwnd_, L"Please wait for the diagnosis to finish or cancel it first.", PCHC_PRODUCT_WNAME,
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    auto loaded = loadReportFile(path);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    if (!loaded) {
        MessageBoxW(hwnd_, loaded.error().c_str(), L"View Saved Report - " PCHC_PRODUCT_WNAME, MB_OK | MB_ICONWARNING);
        return;
    }
    // Findings stay exactly as saved: re-running today's rules would change what that run concluded.
    report_ = std::make_unique<Report>(std::move(*loaded));
    viewingSaved_ = fileNameOf(path);
    for (HWND list : lists_) ListView_DeleteAllItems(list);
    SendMessageW(progress_, PBM_SETPOS, 0, 0);
    populate(*report_);
    showTab(kHealth);
    updateSaveMenu();
    std::wstring title = PCHC_PRODUCT_WNAME L" " PCHC_VERSION_WSTRING;
    if (elevated_) title += L" (Administrator)";
    SetWindowTextW(hwnd_, (title + L" - " + viewingSaved_ + L" (saved report)").c_str());
    // Short enough for the status bar; the file name is in the title. F5 checks this PC instead.
    std::wstring status = L"Saved report";
    if (!report_->machineName.empty()) status += L" of " + report_->machineName;
    if (report_->startedUnixMs > 0) status += L", taken " + formatUtc(report_->startedUnixMs);
    status += L" (not live data)";
    setStatus(status);
    showAccessLevel(report_->elevated, true);
}

// The status bar's middle part: the rights the shown results were collected with.
void MainWindow::showAccessLevel(bool elevated, bool savedReport) {
    const wchar_t* text = savedReport ? (elevated ? L"Saved as administrator" : L"Saved as standard user")
                                      : (elevated ? L"Administrator" : L"Standard user (limited data)");
    SendMessageW(statusBar_, SB_SETTEXTW, 1, reinterpret_cast<LPARAM>(text));
}

void MainWindow::viewSavedReportFromDialog() {
    if (const auto path = pickReportFile(hwnd_, L"View a saved report (JSON)")) viewSavedReport(*path);
}

void MainWindow::stopViewingSaved() {
    if (viewingSaved_.empty()) return;
    viewingSaved_.clear();
    showAccessLevel(elevated_, false);
    std::wstring title = PCHC_PRODUCT_WNAME L" " PCHC_VERSION_WSTRING;
    if (elevated_) title += L" (Administrator)";
    SetWindowTextW(hwnd_, title.c_str());
}

void MainWindow::mergeActiveResults(Report& report) const {
    if (activeResults_.empty()) return;
    for (const ActiveTestResult& r : activeResults_) active::mergeIntoReport(report, r.first, r.second);
    rules::applyRules(report);
}

void MainWindow::onProgress() {
    progressPosted_ = false;
    ProgressUpdate u;
    {
        platform::ScopedLock lock(mutex_);
        u = latest_;
    }
    SendMessageW(progress_, PBM_SETPOS, static_cast<WPARAM>(u.overall * kProgressRange), 0);
    setStatus(u.collectorName + L" (" + std::to_wstring(u.index + 1) + L"/" + std::to_wstring(u.count) +
              L"): " + u.message);
}

void MainWindow::onFinished() {
    worker_.join();
    {
        platform::ScopedLock lock(mutex_);
        report_ = std::move(result_);
    }
    if (report_) mergeActiveResults(*report_);
    setRunning(false);
    if (closeWhenDone_) {
        DestroyWindow(hwnd_);
        return;
    }
    SendMessageW(progress_, PBM_SETPOS, kProgressRange, 0);
    if (report_) {
        populate(*report_);
        showTab(kHealth);  // The finished check-up opens on its health summary.
    }

    std::size_t ran = 0;
    for (const CollectorRun& r : report_ ? report_->runs : std::vector<CollectorRun>{})
        if (r.outcome != RunOutcome::Skipped && r.outcome != RunOutcome::Cancelled) ++ran;
    std::wstring text = cancel_ ? L"Diagnosis cancelled. " : L"Diagnosis finished. ";
    text += std::to_wstring(ran) + L" of " + std::to_wstring(report_ ? report_->runs.size() : 0) +
            L" checks ran.";
    if (report_ && report_->runs.empty()) text += L" (No checks are available in this build yet.)";
    setStatus(text);
}

void MainWindow::setRunning(bool running) {
    running_ = running;
    const RECT stripRc{0, 0, scale(4000), stripHeight()};
    InvalidateRect(hwnd_, &stripRc, FALSE);
    EnableWindow(startButton_, !running);
    EnableWindow(cancelButton_, running);
    HMENU menu = GetMenu(hwnd_);
    EnableMenuItem(menu, IDM_TOOLS_START, MF_BYCOMMAND | (running ? MF_GRAYED : MF_ENABLED));
    EnableMenuItem(menu, IDM_TOOLS_CANCEL, MF_BYCOMMAND | (running ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(menu, IDM_TOOLS_ACTIVE_TESTS, MF_BYCOMMAND | (running ? MF_GRAYED : MF_ENABLED));
    if (!elevated_) EnableMenuItem(menu, IDM_TOOLS_ELEVATE, MF_BYCOMMAND | (running ? MF_GRAYED : MF_ENABLED));
    updateSaveMenu();
}

// Saving needs a finished (or cancelled) run's report and no run in progress.
void MainWindow::updateSaveMenu() {
    const UINT state = MF_BYCOMMAND | (report_ && !running_ ? MF_ENABLED : MF_GRAYED);
    HMENU menu = GetMenu(hwnd_);
    for (const UINT id : {IDM_FILE_SAVE, IDM_FILE_EXPORT_HTML, IDM_FILE_EXPORT_JSON, IDM_FILE_EXPORT_TEXT, IDM_FILE_COPY_TEXT,
                           IDM_FILE_COMPARE_CURRENT})
        EnableMenuItem(menu, id, state);
}

void MainWindow::setStatus(const std::wstring& text) {
    SendMessageW(statusBar_, SB_SETTEXTW, 0, reinterpret_cast<LPARAM>(text.c_str()));
}

void MainWindow::populateSummary(const Report* report) {
    HWND list = lists_[kSummary];
    ListView_DeleteAllItems(list);
    const auto summary = summarize(report ? report->findings : std::vector<Finding>{});
    strip_ = {};
    strip_.hasReport = report != nullptr;
    for (const CategorySummary& c : summary) {
        strip_.confirmed += c.confirmed;
        strip_.possible += c.possible;
        strip_.unavailable += c.unavailable;
        strip_.ok += c.ok;
    }
    const RECT stripRc{0, 0, scale(4000), stripHeight()};
    InvalidateRect(hwnd_, &stripRc, FALSE);

    // Row 0 is "All categories", then one row per category; the headline is only counts.
    CategorySummary all;
    for (const CategorySummary& c : summary) {
        all.confirmed += c.confirmed;
        all.possible += c.possible;
        all.unavailable += c.unavailable;
        all.ok += c.ok;
        all.worst = worse(all.worst, c.worst);
    }
    addRow(list, {L"All categories", categoryHeadline(all)}, statusIcon(all.checked() ? all.worst : Status::Unavailable),
           kAllCategories);
    for (const CategorySummary& c : summary)
        addRow(list, {std::wstring(toString(c.category)), categoryHeadline(c)},
               statusIcon(c.checked() ? c.worst : Status::Unavailable), static_cast<LPARAM>(c.category));

    selectedCategory_.reset();
    ListView_SetItemState(list, 0, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    refreshSections();
}

// The Overview page: specs with a health word per part, then uptime and lifetime figures.
void MainWindow::populateOverview(const Report* report) {
    HWND list = lists_[kOverview];
    ListView_DeleteAllItems(list);
    dashboard_ = report ? dashboard::buildDashboard(*report) : dashboard::Dashboard{};
    if (!report) {
        addRow(list, {L"Start a diagnosis (F5) to see this PC's parts, their health and how long they have run.", L"", L""}, I_IMAGENONE, -1);
        return;
    }
    for (std::size_t s = 0; s < dashboard_.sections.size(); ++s) {
        const dashboard::Section& section = dashboard_.sections[s];
        addRow(list, {section.title, L"", L""}, I_IMAGENONE, kSectionHeaderBase - static_cast<LPARAM>(s));
        for (std::size_t i = 0; i < section.rows.size(); ++i) {
            const dashboard::Row& row = section.rows[i];
            addRow(list, {row.item, row.value, row.health.word}, statusIcon(row.health.status), overviewParam(s, i));
        }
    }
}

void MainWindow::populateGuide(const Report* report) {
    const Report empty;
    const Report& r = report ? *report : empty;
    healthSheet_ = guide::healthSheet(r, guide::buildHealthSummary(r, {!viewingSaved_.empty(), viewingSaved_, true}));
    fillSheet(kHealth);
    tipsSheet_ = guide::tipsSheet(r, guide::recommendations(r));
    fillSheet(kTips);
}

// A guide sheet in its list: bold section headers, then one row per line; lParam as on the Overview.
void MainWindow::fillSheet(int tab) {
    const guide::Sheet* sheet = sheetFor(lists_[tab]);
    if (!sheet) return;
    HWND list = lists_[tab];
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    for (std::size_t s = 0; s < sheet->sections.size(); ++s) {
        const guide::SheetSection& section = sheet->sections[s];
        addRow(list, {section.title, L"", L""}, I_IMAGENONE, kSectionHeaderBase - static_cast<LPARAM>(s));
        for (std::size_t i = 0; i < section.rows.size(); ++i) {
            const guide::SheetRow& row = section.rows[i];
            addRow(list, {row.what, row.text, row.status}, row.icon ? statusIcon(*row.icon) : I_IMAGENONE, overviewParam(s, i));
        }
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
}

const guide::Sheet* MainWindow::sheetFor(HWND list) const {
    if (list && list == lists_[kHealth]) return &healthSheet_;
    if (list && list == lists_[kTips]) return &tipsSheet_;
    return nullptr;
}

const guide::SheetRow* MainWindow::sheetRow(HWND list, int item) const {
    const guide::Sheet* sheet = sheetFor(list);
    if (!sheet || item < 0) return nullptr;
    LVITEMW row{};
    row.mask = LVIF_PARAM;
    row.iItem = item;
    if (!ListView_GetItem(list, &row) || row.lParam < 0) return nullptr;
    const auto section = static_cast<std::size_t>(row.lParam >> 16), index = static_cast<std::size_t>(row.lParam & 0xFFFF);
    if (section >= sheet->sections.size() || index >= sheet->sections[section].rows.size()) return nullptr;
    return &sheet->sections[section].rows[index];
}

void MainWindow::openOverviewRow(int item) {
    if (item < 0 || !report_) return;
    LVITEMW row{};
    row.mask = LVIF_PARAM;
    row.iItem = item;
    if (!ListView_GetItem(lists_[kOverview], &row) || row.lParam < 0) return;
    const auto section = static_cast<std::size_t>(row.lParam >> 16), index = static_cast<std::size_t>(row.lParam & 0xFFFF);
    if (section < dashboard_.sections.size() && index < dashboard_.sections[section].rows.size())
        showTab(tabForTarget(dashboard_.sections[section].rows[index].target));
}

MainWindow::Tab MainWindow::tabForTarget(dashboard::Target t) {
    switch (t) {
        case dashboard::Target::System: return kSystem;
        case dashboard::Target::Processor: return kProcessor;
        case dashboard::Target::Memory: return kMemory;
        case dashboard::Target::Storage: return kStorage;
        case dashboard::Target::Graphics: return kGpu;
        case dashboard::Target::Network: return kNetwork;
        case dashboard::Target::Stability: return kStability;
        case dashboard::Target::OsSecurity: return kOsSecurity;
        case dashboard::Target::Configuration: return kConfig;
        case dashboard::Target::Lifetime: return kLifetime;
        case dashboard::Target::Power: return kPower;
        case dashboard::Target::Devices: return kDevices;
        case dashboard::Target::Services: return kServices;
        case dashboard::Target::Findings: return kFindings;
        case dashboard::Target::Log: return kLog;
    }
    return kSummary;
}

void MainWindow::showDetails(const std::wstring& text) { SetWindowTextW(details_, text.c_str()); }

// Rebuilds the grouped Summary sections for the selected category (or all of them).
void MainWindow::refreshSections() {
    ListView_DeleteAllItems(sections_);
    ListView_RemoveAllGroups(sections_);

    const auto placeholder = [&](const wchar_t* text) { addRow(sections_, {text, L""}, I_IMAGENONE, -1); };
    if (!report_) {
        placeholder(L"Start a diagnosis (F5) to see results here.");
        showDetails(kDetailsHint);
        return;
    }

    // Section header rows are drawn bold on a tinted background (see onCustomDrawSections).
    const Summary summary = buildSummary(report_->findings, selectedCategory_);
    bool any = false;
    for (const SummarySection& section : summary.sections) {
        if (section.items.empty()) continue;
        any = true;
        addRow(sections_, {section.title + L" (" + std::to_wstring(section.items.size()) + L")", L""}, I_IMAGENONE,
               kSectionHeaderBase - static_cast<LPARAM>(section.id));
        for (const SummaryItem& item : section.items)
            addRow(sections_, {item.text, std::wstring(toString(item.category))}, statusIcon(item.status),
                   static_cast<LPARAM>(item.finding));
    }
    if (!any)
        placeholder(report_->findings.empty() ? L"No findings: no checks produced results in this build yet."
                                              : L"No findings in this category.");
}

// Header rows of the Summary list: bold text on a light tint, so the sections read as groups
// without relying on the list view's group mode.
LRESULT MainWindow::onCustomDrawSections(NMLVCUSTOMDRAW* cd) {
    switch (cd->nmcd.dwDrawStage) {
        case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
        case CDDS_ITEMPREPAINT:
            if (!isSectionHeader(cd->nmcd.lItemlParam)) return CDRF_DODEFAULT;
            SelectObject(cd->nmcd.hdc, boldFont_);
            cd->clrTextBk = RGB(228, 235, 245);
            cd->clrText = GetSysColor(COLOR_WINDOWTEXT);
            return CDRF_NEWFONT | CDRF_NOTIFYSUBITEMDRAW;
        case CDDS_ITEMPREPAINT | CDDS_SUBITEM:
            cd->clrTextBk = RGB(228, 235, 245);
            return CDRF_NEWFONT;
        default: return CDRF_DODEFAULT;
    }
}

// Selection in the category overview filters the sections; selection in a findings list shows details.
void MainWindow::onSelectionChanged(HWND list, int item) {
    if (item < 0) return;
    LVITEMW row{};
    row.mask = LVIF_PARAM;
    row.iItem = item;
    if (!ListView_GetItem(list, &row)) return;

    if (const guide::Sheet* sheet = sheetFor(list)) {
        if (isSectionHeader(row.lParam)) {
            const auto section = static_cast<std::size_t>(kSectionHeaderBase - row.lParam);
            if (section < sheet->sections.size()) showDetails(sheet->sections[section].title + L"\r\n\r\n" + sheet->sections[section].meaning);
        } else if (const guide::SheetRow* r = sheetRow(list, item)) {
            showDetails(r->details.empty() ? r->what + L"\r\n" + r->text : r->details);
        }
        return;
    }
    if (list == lists_[kOverview]) {
        if (!report_) return;
        if (isSectionHeader(row.lParam)) {
            const auto section = static_cast<std::size_t>(kSectionHeaderBase - row.lParam);
            if (section < dashboard_.sections.size())
                showDetails(dashboard_.sections[section].title + L"\r\n\r\n" + dashboard_.sections[section].meaning);
            return;
        }
        const auto section = static_cast<std::size_t>(row.lParam >> 16), index = static_cast<std::size_t>(row.lParam & 0xFFFF);
        if (section < dashboard_.sections.size() && index < dashboard_.sections[section].rows.size())
            showDetails(dashboard::describeRow(*report_, dashboard_.sections[section].rows[index]));
        return;
    }
    if (list == lists_[kSummary]) {
        if (row.lParam == kAllCategories) {
            selectedCategory_.reset();
            showDetails(kDetailsHint);
        } else {
            selectedCategory_ = static_cast<Category>(row.lParam);
            if (report_) {
                const auto counts = summarize(report_->findings)[static_cast<std::size_t>(*selectedCategory_)];
                showDetails(std::wstring(toString(*selectedCategory_)) + L"\r\n" + categoryHeadline(counts) +
                            L"\r\n\r\n" + kDetailsHint);
            }
        }
        refreshSections();
        return;
    }
    if (list == sections_ && report_ && isSectionHeader(row.lParam)) {
        const Summary summary = buildSummary(report_->findings, selectedCategory_);
        const auto& section = summary.sections[static_cast<std::size_t>(kSectionHeaderBase - row.lParam)];
        showDetails(section.title + L" (" + std::to_wstring(section.items.size()) + L")\r\n\r\n" + section.meaning);
        return;
    }
    if (list == lists_[kDevices] && report_) {
        showDetails(describeDevicesRow(*report_, row.lParam));
        return;
    }
    if (list == lists_[kStability] && report_) {
        showDetails(describeStabilityRow(*report_, row.lParam));
        return;
    }
    if ((list == sections_ || list == lists_[kFindings]) && report_ && row.lParam >= 0 &&
        static_cast<std::size_t>(row.lParam) < report_->findings.size())
        showDetails(describeFinding(report_->findings[static_cast<std::size_t>(row.lParam)]));
}

bool MainWindow::tabHasDetails(int tab) {
    return tab == kHealth || tab == kTips || tab == kOverview || tab == kSummary || tab == kFindings || tab == kDevices || tab == kStability;
}

// The overview's "system/..." components live on the System tab, the processor collector's
// "cpu/..." on the Processor tab and the memory collector's "memory/..." on the Memory tab;
// everything else goes by category.
MainWindow::Tab MainWindow::tabFor(const Component& c) {
    if (overview::isOverviewComponent(c.id)) return kSystem;
    if (lifetime::isLifetimeComponent(c.id)) return kLifetime;  // Before the category switch: GPU entries live here too.
    if (active::isActiveTestComponent(c))  // Active test results sit with what they tested.
        return c.category == Category::Memory ? kMemory : c.category == Category::Storage ? kStorage : kProcessor;
    if (devices::isDevicesTabComponent(c)) return kDevices;
    if (power::isPowerComponent(c)) return kPower;
    if (std::wstring_view(c.id).substr(0, cpu::kCpuIdPrefix.size()) == cpu::kCpuIdPrefix) return kProcessor;
    if (std::wstring_view(c.id).substr(0, memory::kMemoryIdPrefix.size()) == memory::kMemoryIdPrefix) return kMemory;
    if (std::wstring_view(c.id).starts_with(config::kConfigIdPrefix)) return kConfig;
    if (std::wstring_view(c.id).starts_with(services::kServicesIdPrefix)) return kServices;
    if (std::wstring_view(c.id).starts_with(network::kNetworkIdPrefix)) return kNetwork;
    switch (c.category) {
        case Category::Storage: return kStorage;
        case Category::Stability: return kStability;
        case Category::Graphics: return kGpu;
        case Category::OsIntegrity:
        case Category::Security:
        case Category::Configuration:
        case Category::Performance: return kOsSecurity;
        case Category::System:
        case Category::Processor:
        case Category::Memory:
        case Category::Battery:
        case Category::Thermal: break;
    }
    return kHardware;
}

void MainWindow::populate(const Report& report) {
    populateSummary(&report);
    populateOverview(&report);
    populateGuide(&report);

    for (std::size_t i = 0; i < report.findings.size(); ++i) {
        const Finding& f = report.findings[i];
        addRow(lists_[kFindings],
               {std::wstring(toString(f.status)), std::wstring(toString(f.category)), f.subject, f.title},
               statusIcon(f.status), static_cast<LPARAM>(i));
    }

    populateDevicesList(lists_[kDevices], report);
    populateStabilityList(lists_[kStability], report);
    for (const Component& c : report.components) {
        const Tab tab = tabFor(c);
        if (tab == kStability) continue;  // The Stability tab has its own event view.
        if (tab == kDevices) continue;    // So does the Devices tab (grouped, with details, and its roll-up).
        for (const Property& p : c.properties) {
            std::wstring value = formatValue(p.value);
            if (const auto* u = std::get_if<Unavailable>(&p.value); u && !u->reason.empty())
                value += L" (" + u->reason + L")";
            else if (!p.unit.empty())
                value += L" " + p.unit;
            const std::wstring label = active::isActiveTestComponent(c) ? std::wstring(active::propertyLabel(p.key))
                                       : tab == kGpu          ? std::wstring(gpu::propertyLabel(p.key))
                                       : tab == kPower      ? std::wstring(power::propertyLabel(p.key))
                                       : tab == kOsSecurity && os::propertyLabel(p.key) != p.key ? os::propertyLabel(p.key)
                                       : tab == kConfig && config::propertyLabel(p.key) != p.key ? config::propertyLabel(p.key)
                                       : tab == kServices                                      ? services::propertyLabel(p.key)
                                       : tab == kNetwork                                       ? network::propertyLabel(p.key)
                                       : tab == kLifetime                                      ? std::wstring(lifetime::propertyLabel(p.key))
                                                            : std::wstring(overview::propertyLabel(p.key));
            addRow(lists_[tab], {c.name, label, value, p.source});
        }
    }

    for (const CollectorRun& r : report.runs)
        addRow(lists_[kLog],
               {r.name, std::wstring(toString(r.outcome)), std::to_wstring(r.durationMs), r.message},
               statusIcon(outcomeStatus(r.outcome)));
}

}  // namespace pchc::ui
