#include "ui/main_window.h"

#include <commctrl.h>
#include <objbase.h>

#include <algorithm>
#include <span>
#include <string>
#include <vector>

#include "app/resource_ids.h"
#include "app/version.h"
#include "collectors/registry.h"
#include "core/export/report_export.h"
#include "core/overview/labels.h"
#include "core/overview/system_overview.h"
#include "platform/clipboard.h"
#include "platform/dpi.h"
#include "platform/elevation.h"
#include "platform/files.h"
#include "ui/list_view.h"
#include "ui/report_save.h"
#include "ui/status_icons.h"

namespace pchc::ui {
namespace {

constexpr wchar_t kWindowClass[] = L"PcHealthCheckMainWindow";
constexpr UINT WM_APP_PROGRESS = WM_APP + 1;
constexpr UINT WM_APP_FINISHED = WM_APP + 2;
constexpr int kProgressRange = 1000;

enum ControlId : int { kIdTabs = 200, kIdStart, kIdCancel, kIdProgress, kIdStatus, kIdListBase = 300 };

const wchar_t* const kTabTitles[] = {L"Summary",   L"System",         L"Findings", L"Hardware",
                                     L"Storage",   L"Stability",      L"OS && Security", L"Log"};

// Which categories each component tab shows. Numbers are the Tab enum values (kHardware = 3...);
// the System tab is routed by component id instead, see populate().
bool tabShows(int tab, Category c) {
    switch (tab) {
        case 3:  // Hardware
            return c == Category::System || c == Category::Processor || c == Category::Memory ||
                   c == Category::Graphics || c == Category::Battery || c == Category::Thermal;
        case 4: return c == Category::Storage;
        case 5: return c == Category::Stability;
        case 6:  // OS & Security
            return c == Category::OsIntegrity || c == Category::Security || c == Category::Configuration ||
                   c == Category::Performance;
        default: return false;
    }
}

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

std::wstring countText(std::size_t n) { return n ? std::to_wstring(n) : std::wstring(L"-"); }

}  // namespace

MainWindow::~MainWindow() {
    // Normally the worker is already joined (WM_CLOSE waits for it); this is a safety net.
    cancel_ = true;
    worker_.join();
    if (font_) DeleteObject(font_);
    if (boldFont_) DeleteObject(boldFont_);
    if (icons_) ImageList_Destroy(icons_);
}

bool MainWindow::create(HINSTANCE instance, int showCmd) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &MainWindow::wndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAINMENU);
    wc.lpszClassName = kWindowClass;
    if (!RegisterClassExW(&wc)) return false;

    dpi_ = platform::windowDpi(nullptr);  // Monitor of the first window; corrected after creation.
    elevated_ = platform::isProcessElevated();

    std::wstring title = PCHC_PRODUCT_WNAME L" " PCHC_VERSION_WSTRING;
    if (elevated_) title += L" (Administrator)";
    hwnd_ = CreateWindowExW(0, kWindowClass, title.c_str(), WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                            CW_USEDEFAULT, scale(760), scale(560), nullptr, nullptr, instance, this);
    if (!hwnd_) return false;
    if (const int actual = platform::windowDpi(hwnd_); actual != dpi_) {
        RECT rc;
        GetWindowRect(hwnd_, &rc);
        rc.right = rc.left + MulDiv(rc.right - rc.left, actual, dpi_);
        rc.bottom = rc.top + MulDiv(rc.bottom - rc.top, actual, dpi_);
        applyDpi(actual, &rc);
    }
    ShowWindow(hwnd_, showCmd);
    UpdateWindow(hwnd_);
    return true;
}

LRESULT CALLBACK MainWindow::wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* self = static_cast<MainWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
        self->hwnd_ = hwnd;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    auto* self = reinterpret_cast<MainWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    return self ? self->handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT MainWindow::handle(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: createChildren(); return 0;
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
            mmi->ptMinTrackSize = {scale(600), scale(420)};
            return 0;
        }
        case WM_NOTIFY: {
            const auto* hdr = reinterpret_cast<const NMHDR*>(lp);
            if (hdr->hwndFrom == tabs_ && hdr->code == TCN_SELCHANGE) showTab(TabCtrl_GetCurSel(tabs_));
            return 0;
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

    tabs_ = createChild(hwnd_, 0, WC_TABCONTROLW, L"", WS_CLIPSIBLINGS | WS_TABSTOP, kIdTabs);
    for (int i = 0; i < kTabCount; ++i) {
        TCITEMW item{};
        item.mask = TCIF_TEXT;
        item.pszText = const_cast<wchar_t*>(kTabTitles[i]);
        TabCtrl_InsertItem(tabs_, i, &item);
    }

    lists_[kSummary] = createReportList(hwnd_, kIdListBase + static_cast<int>(kSummary),
                                        {{L"Category", 160},
                                         {L"Status", 120},
                                         {L"Problems", 70},
                                         {L"Possible", 70},
                                         {L"Not verified", 80},
                                         {L"OK", 50}},
                                        dpi_);
    lists_[kFindings] = createReportList(
        hwnd_, kIdListBase + static_cast<int>(kFindings),
        {{L"Status", 130}, {L"Category", 100}, {L"Subject", 170}, {L"Finding", 300}}, dpi_);
    // The System tab's values include the reason for anything unavailable, so Value gets the width.
    lists_[kSystem] = createReportList(hwnd_, kIdListBase + static_cast<int>(kSystem),
                                       {{L"Component", 125}, {L"Property", 135}, {L"Value", 290}, {L"Source", 170}}, dpi_);
    for (int t : {kHardware, kStorage, kStability, kOsSecurity}) {
        lists_[t] = createReportList(hwnd_, kIdListBase + static_cast<int>(t),
                                     {{L"Component", 160}, {L"Property", 160}, {L"Value", 170}, {L"Source", 190}},
                                     dpi_);
    }
    lists_[kLog] = createReportList(hwnd_, kIdListBase + static_cast<int>(kLog),
                                    {{L"Collector", 220}, {L"Outcome", 90}, {L"Time (ms)", 70}, {L"Details", 320}},
                                    dpi_);

    updateIcons();

    progress_ = createChild(hwnd_, 0, PROGRESS_CLASSW, L"", PBS_SMOOTH, kIdProgress);
    SendMessageW(progress_, PBM_SETRANGE32, 0, kProgressRange);
    startButton_ = createChild(hwnd_, 0, WC_BUTTONW, L"&Start Diagnosis", WS_TABSTOP | BS_DEFPUSHBUTTON, kIdStart);
    cancelButton_ = createChild(hwnd_, 0, WC_BUTTONW, L"&Cancel", WS_TABSTOP | WS_DISABLED, kIdCancel);
    statusBar_ = createChild(hwnd_, 0, STATUSCLASSNAMEW, L"", SBARS_SIZEGRIP, kIdStatus);

    layoutStatusBar();
    SendMessageW(statusBar_, SB_SETTEXTW, 1,
                 reinterpret_cast<LPARAM>(elevated_ ? L"Administrator" : L"Standard user (limited data)"));
    SendMessageW(statusBar_, SB_SETTEXTW, 2, reinterpret_cast<LPARAM>(L"Version " PCHC_VERSION_WSTRING));
    setStatus(L"Ready. Press Start Diagnosis (F5) to begin a read-only check-up.");

    updateFonts();

    if (elevated_) EnableMenuItem(GetMenu(hwnd_), IDM_TOOLS_ELEVATE, MF_BYCOMMAND | MF_GRAYED);
    populateSummary(nullptr);
    showTab(kSummary);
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
    for (int t : {kSummary, kFindings, kLog}) ListView_SetImageList(lists_[t], fresh, LVSIL_SMALL);
    if (icons_) ImageList_Destroy(icons_);
    icons_ = fresh;
}

void MainWindow::layoutStatusBar() {
    const int parts[] = {scale(430), scale(620), -1};
    SendMessageW(statusBar_, SB_SETPARTS, 3, reinterpret_cast<LPARAM>(parts));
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

    for (HWND list : lists_) {
        HWND header = ListView_GetHeader(list);
        for (int i = 0, n = Header_GetItemCount(header); i < n; ++i)
            ListView_SetColumnWidth(list, i, MulDiv(ListView_GetColumnWidth(list, i), dpi_, oldDpi));
    }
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

    HDWP dwp = BeginDeferWindowPos(4 + kTabCount);
    const int tabTop = stripHeight() + margin;
    const int tabH = bottomY - margin - tabTop + scale(2);
    dwp = DeferWindowPos(dwp, tabs_, nullptr, margin, tabTop, width, tabH, SWP_NOZORDER);

    RECT page{margin, tabTop, margin + width, tabTop + tabH};
    TabCtrl_AdjustRect(tabs_, FALSE, &page);
    for (HWND list : lists_)
        dwp = DeferWindowPos(dwp, list, HWND_TOP, page.left, page.top, page.right - page.left, page.bottom - page.top,
                             0);

    const int cancelX = rc.right - margin - buttonW;
    const int startX = cancelX - gap - buttonW;
    dwp = DeferWindowPos(dwp, progress_, nullptr, margin, bottomY + (buttonH - progressH) / 2,
                         startX - gap - margin, progressH, SWP_NOZORDER);
    dwp = DeferWindowPos(dwp, startButton_, nullptr, startX, bottomY, buttonW, buttonH, SWP_NOZORDER);
    dwp = DeferWindowPos(dwp, cancelButton_, nullptr, cancelX, bottomY, buttonW, buttonH, SWP_NOZORDER);
    EndDeferWindowPos(dwp);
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

void MainWindow::showTab(int tab) {
    for (int i = 0; i < kTabCount; ++i) ShowWindow(lists_[i], i == tab ? SW_SHOW : SW_HIDE);
    TabCtrl_SetCurSel(tabs_, tab);
}

void MainWindow::onCommand(int id) {
    switch (id) {
        case kIdStart:
        case IDM_TOOLS_START: startDiagnosis(); break;
        case kIdCancel:
        case IDM_TOOLS_CANCEL: cancelDiagnosis(); break;
        case IDM_TOOLS_ELEVATE: restartElevated(); break;
        case IDM_FILE_EXIT: PostMessageW(hwnd_, WM_CLOSE, 0, 0); break;
        case IDM_HELP_ABOUT:
            MessageBoxW(hwnd_,
                        PCHC_PRODUCT_WNAME L" " PCHC_VERSION_WSTRING L"\n\n"
                                           L"Portable, read-only Windows health check-up.\n"
                                           L"Never changes system settings. Stress tests are opt-in.\n"
                                           L"Results are confirmed, possible, or unavailable - never guessed.\n\n"
                                           L"License: GPL-3.0",
                        L"About " PCHC_PRODUCT_WNAME, MB_OK | MB_ICONINFORMATION);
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
    populateSummary(nullptr);  // Back to "Not checked" and an empty header strip.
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
    setRunning(false);
    if (closeWhenDone_) {
        DestroyWindow(hwnd_);
        return;
    }
    SendMessageW(progress_, PBM_SETPOS, kProgressRange, 0);
    if (report_) populate(*report_);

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
    if (!elevated_) EnableMenuItem(menu, IDM_TOOLS_ELEVATE, MF_BYCOMMAND | (running ? MF_GRAYED : MF_ENABLED));
    updateSaveMenu();
}

// Saving needs a finished (or cancelled) run's report and no run in progress.
void MainWindow::updateSaveMenu() {
    const UINT state = MF_BYCOMMAND | (report_ && !running_ ? MF_ENABLED : MF_GRAYED);
    HMENU menu = GetMenu(hwnd_);
    for (const UINT id : {IDM_FILE_SAVE, IDM_FILE_EXPORT_HTML, IDM_FILE_EXPORT_JSON, IDM_FILE_EXPORT_TEXT, IDM_FILE_COPY_TEXT})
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
    for (const CategorySummary& s : summary) {
        if (!s.checked()) {
            addRow(list, {std::wstring(toString(s.category)), L"Not checked", L"-", L"-", L"-", L"-"},
                   statusIcon(Status::Unavailable));
            continue;
        }
        addRow(list, {std::wstring(toString(s.category)), std::wstring(toString(s.worst)), countText(s.confirmed),
                      countText(s.possible), countText(s.unavailable), countText(s.ok)},
               statusIcon(s.worst));
    }
}

void MainWindow::populate(const Report& report) {
    populateSummary(&report);

    for (const Finding& f : report.findings)
        addRow(lists_[kFindings],
               {std::wstring(toString(f.status)), std::wstring(toString(f.category)), f.subject, f.title},
               statusIcon(f.status));

    // The overview's "system/..." components all live on the System tab; the other component tabs
    // show everything else by category.
    for (int t : {kSystem, kHardware, kStorage, kStability, kOsSecurity}) {
        for (const Component& c : report.components) {
            const bool isOverview = overview::isOverviewComponent(c.id);
            if (t == kSystem ? !isOverview : (isOverview || !tabShows(t, c.category))) continue;
            for (const Property& p : c.properties) {
                std::wstring value = formatValue(p.value);
                if (const auto* u = std::get_if<Unavailable>(&p.value); u && !u->reason.empty())
                    value += L" (" + u->reason + L")";
                else if (!p.unit.empty())
                    value += L" " + p.unit;
                const std::wstring key = t == kSystem ? std::wstring(overview::propertyLabel(p.key)) : p.key;
                addRow(lists_[t], {c.name, key, value, p.source});
            }
        }
    }

    for (const CollectorRun& r : report.runs)
        addRow(lists_[kLog],
               {r.name, std::wstring(toString(r.outcome)), std::to_wstring(r.durationMs), r.message},
               statusIcon(outcomeStatus(r.outcome)));
}

}  // namespace pchc::ui
