// Main window: menu, tab control with dense list views, Start/Cancel buttons, progress bar
// and status bar. Per-monitor DPI aware. Owns the diagnosis worker thread.
#pragma once

#include <windows.h>
#include <commctrl.h>

#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "core/dashboard/dashboard.h"
#include "core/guide/recommendations.h"
#include "core/guide/sheet.h"
#include "core/model.h"
#include "core/runner.h"
#include "platform/thread.h"

namespace pchc::ui {

class MainWindow {
public:
    MainWindow() = default;
    ~MainWindow();
    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    // With `savedReport` the window opens showing that JSON report instead of an empty one.
    bool create(HINSTANCE instance, int showCmd, const std::wstring& savedReport = {});
    HWND hwnd() const { return hwnd_; }

private:
    enum Tab : int { kHealth, kTips, kOverview, kSummary, kSystem, kFindings, kProcessor, kMemory, kHardware, kStorage, kGpu, kPower, kDevices, kNetwork, kLifetime, kStability, kOsSecurity, kConfig, kServices, kLog, kTabCount };

    // The component tab that lists a component's properties.
    static Tab tabFor(const Component& c);
    static bool tabHasDetails(int tab);

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp);

    void createChildren();
    void layout();
    void applyDpi(int dpi, const RECT* suggested);
    void updateFonts();
    void layoutStatusBar();
    void updateIcons();
    void paintStrip(HDC dc);
    void refreshSections();
    LRESULT onCustomDrawSections(NMLVCUSTOMDRAW* cd);
    void showDetails(const std::wstring& text);
    void onSelectionChanged(HWND list, int item);
    int stripHeight() const { return scale(34); }
    void showTab(int tab);
    void buildNavigation();
    void onNavSelectionChanged(HTREEITEM item);
    void stepPage(int direction);  // Ctrl+Tab / Ctrl+Shift+Tab: next or previous page.
    void toggleNavFocus();         // F6: between the navigation tree and the page.
    void showAbout();
    void onCommand(int id);
    void startDiagnosis();
    void cancelDiagnosis();
    void restartElevated();
    void openActiveTests();
    // Shows a saved JSON report as if it were the last result; nothing on this PC is read.
    void viewSavedReport(const std::wstring& path);
    void viewSavedReportFromDialog();
    void showAccessLevel(bool elevated, bool savedReport);
    void stopViewingSaved();  // Back to this PC's own results (window title included).
    void mergeActiveResults(Report& report) const;
    void onProgress();
    void onFinished();
    void setRunning(bool running);
    void updateSaveMenu();
    void setStatus(const std::wstring& text);
    void populate(const Report& report);
    void populateSummary(const Report* report);
    void populateOverview(const Report* report);
    void openOverviewRow(int item);  // Enter / double-click: the row's detail page.
    void populateGuide(const Report* report);  // Health summary and What you can do pages.
    void fillSheet(int tab);
    const guide::Sheet* sheetFor(HWND list) const;
    const guide::SheetRow* sheetRow(HWND list, int item) const;
    static Tab tabForTarget(dashboard::Target t);
    int scale(int px) const { return MulDiv(px, dpi_, 96); }

    HWND hwnd_ = nullptr;
    HWND nav_ = nullptr;       // Navigation tree on the left: one entry per page, in groups.
    std::array<HTREEITEM, kTabCount> navItems_{};
    int currentTab_ = kHealth;
    bool navSyncing_ = false;  // Set while the code (not the user) moves the tree selection.
    std::array<HWND, kTabCount> lists_{};
    HWND sections_ = nullptr;  // Summary tab: grouped findings (problems, wear, actions...).
    HWND details_ = nullptr;   // Read-only details of the selected finding.
    HWND startButton_ = nullptr;
    HWND cancelButton_ = nullptr;
    HWND progress_ = nullptr;
    HWND statusBar_ = nullptr;
    HFONT font_ = nullptr;
    HFONT boldFont_ = nullptr;
    std::optional<Category> selectedCategory_;  // Summary filter; empty = all categories.
    HIMAGELIST icons_ = nullptr;  // Status indicators shared by the list views.
    int dpi_ = 96;

    // What the header strip shows: counts over all findings of the last completed report.
    struct StripState {
        bool hasReport = false;
        std::size_t confirmed = 0, possible = 0, unavailable = 0, ok = 0;
    } strip_;
    bool elevated_ = false;

    // Worker state. The worker writes `latest_` / `result_` under `mutex_` and posts a
    // message; `progressPosted_` coalesces progress messages so the queue never floods.
    platform::Thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> progressPosted_{false};
    platform::SrwLock mutex_;
    ProgressUpdate latest_;
    std::unique_ptr<Report> result_;
    bool running_ = false;
    bool closeWhenDone_ = false;
    std::unique_ptr<Report> report_;  // Last completed report (UI thread only).
    std::wstring viewingSaved_;       // File name of the saved report on screen; empty: this PC's results.
    dashboard::Dashboard dashboard_;  // Overview page rows of `report_`.
    guide::Sheet healthSheet_;        // Health summary page rows of `report_`.
    guide::Sheet tipsSheet_;          // What you can do page rows of `report_`.
    // Opt-in active test results of this session (component + run). Kept across check-ups and
    // merged into every report until the program closes.
    std::vector<std::pair<Component, CollectorRun>> activeResults_;
};

}  // namespace pchc::ui
