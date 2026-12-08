#include "ui/compare_window.h"

#include <commctrl.h>
#include <commdlg.h>

#include <algorithm>
#include <array>
#include <memory>
#include <optional>

#include "app/version.h"
#include "core/compare/compare_export.h"
#include "core/format.h"
#include "platform/dpi.h"
#include "platform/win_error.h"
#include "ui/app_icon.h"
#include "ui/compare_files.h"
#include "ui/list_view.h"
#include "ui/window_placement.h"

namespace pchc::ui {
namespace {

using namespace pchc::compare;

constexpr wchar_t kClass[] = L"PcHealthCheckCompareWindow";
constexpr int kIdList = 9101, kIdDetails = 9102, kIdExportHtml = 9103, kIdExportText = 9104, kIdClose = 9105;
constexpr COLORREF kWorseColor = RGB(170, 30, 30);
constexpr COLORREF kBetterColor = RGB(25, 110, 35);
constexpr COLORREF kMinorColor = RGB(105, 105, 105);

std::wstring join(const std::vector<std::wstring>& lines, const wchar_t* sep) {
    std::wstring s;
    for (std::size_t i = 0; i < lines.size(); ++i) s += (i ? sep : L"") + lines[i];
    return s;
}

class CompareWindow {
public:
    CompareWindow(Comparison c, bool quitOnClose) : cmp_(std::move(c)), quitOnClose_(quitOnClose) {}

    bool create(HINSTANCE instance, HWND owner) {
        static const ATOM atom = [&] {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = &CompareWindow::wndProc;
            wc.hInstance = instance;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            setClassIcons(wc, instance);
            wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
            wc.lpszClassName = kClass;
            return RegisterClassExW(&wc);
        }();
        if (!atom) return false;
        dpi_ = platform::windowDpi(owner);
        hwnd_ = CreateWindowExW(0, kClass, L"Compare Reports - " PCHC_PRODUCT_WNAME, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, scale(1040), scale(700), owner, nullptr, instance, this);
        if (!hwnd_) return false;
        if (const int actual = platform::windowDpi(hwnd_); actual != dpi_) {
            RECT rc;
            GetWindowRect(hwnd_, &rc);
            rc.right = rc.left + MulDiv(rc.right - rc.left, actual, dpi_);
            rc.bottom = rc.top + MulDiv(rc.bottom - rc.top, actual, dpi_);
            applyDpi(actual, &rc);
        }
        fitToWorkArea(hwnd_);
        ShowWindow(hwnd_, SW_SHOWNORMAL);
        UpdateWindow(hwnd_);
        return true;
    }

private:
    Comparison cmp_;
    bool quitOnClose_;
    HWND hwnd_ = nullptr, head_ = nullptr, info_ = nullptr, warn_ = nullptr, list_ = nullptr, details_ = nullptr;
    HWND exportHtml_ = nullptr, exportText_ = nullptr, close_ = nullptr;
    HFONT font_ = nullptr, bold_ = nullptr;
    int dpi_ = 96;

    int scale(int v) const { return MulDiv(v, dpi_, 96); }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* self = static_cast<CompareWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd_ = hwnd;
            platform::enableNonClientDpiScaling(hwnd);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<CompareWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);
        const LRESULT r = self->handle(msg, wp, lp);
        if (msg == WM_NCDESTROY) {
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            delete self;
        }
        return r;
    }

    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_CREATE: createChildren(); return 0;
            case WM_SIZE: layout(); return 0;
            case WM_GETMINMAXINFO: {
                reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {scale(640), scale(460)};
                return 0;
            }
            case WM_DPICHANGED: applyDpi(HIWORD(wp), reinterpret_cast<const RECT*>(lp)); return 0;
            case WM_NOTIFY: {
                const auto* hdr = reinterpret_cast<const NMHDR*>(lp);
                if (hdr->hwndFrom == list_ && hdr->code == NM_CUSTOMDRAW) return onCustomDraw(reinterpret_cast<NMLVCUSTOMDRAW*>(lp));
                if (hdr->hwndFrom == list_ && hdr->code == LVN_ITEMCHANGED) {
                    const auto* nm = reinterpret_cast<const NMLISTVIEW*>(lp);
                    if ((nm->uChanged & LVIF_STATE) && (nm->uNewState & LVIS_SELECTED)) showDetails(nm->lParam);
                }
                return 0;
            }
            case WM_CTLCOLORSTATIC:
                if (reinterpret_cast<HWND>(lp) == details_) {
                    SetBkColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOW));
                    SetTextColor(reinterpret_cast<HDC>(wp), GetSysColor(COLOR_WINDOWTEXT));
                    return reinterpret_cast<LRESULT>(GetSysColorBrush(COLOR_WINDOW));
                }
                return DefWindowProcW(hwnd_, msg, wp, lp);
            case WM_COMMAND:
                switch (LOWORD(wp)) {
                    case kIdExportHtml: exportTo(OutputKind::Html); break;
                    case kIdExportText: exportTo(OutputKind::Text); break;
                    case kIdClose: DestroyWindow(hwnd_); break;
                }
                return 0;
            case WM_DESTROY:
                if (font_) DeleteObject(font_);
                if (bold_) DeleteObject(bold_);
                font_ = bold_ = nullptr;
                if (quitOnClose_) PostQuitMessage(0);
                return 0;
            default: return DefWindowProcW(hwnd_, msg, wp, lp);
        }
    }

    HWND child(const wchar_t* cls, const wchar_t* text, DWORD style, int id, DWORD ex = 0) {
        return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, hwnd_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    }

    std::wstring infoText() const {
        auto describe = [](const wchar_t* label, const ReportInfo& r) {
            std::wstring s = std::wstring(label) + L": ";
            if (!r.source.empty()) s += r.source + L"  -  ";
            s += r.machine.empty() ? L"(unnamed computer)" : r.machine;
            s += L", started " + pchc::formatUtc(r.startedUnixMs);
            if (r.startedUnixMs <= 0) s = std::wstring(label) + L": " + (r.source.empty() ? L"(unnamed)" : r.source) + L", start time unknown";
            s += r.elevated ? L", as administrator" : L", as a standard user";
            return s;
        };
        return describe(L"Older", cmp_.older) + L"\r\n" + describe(L"Newer", cmp_.newer) + L"\r\nTime between the reports: " +
               describeInterval(cmp_);
    }

    void createChildren() {
        font_ = platform::createMessageFont(dpi_);
        bold_ = platform::createMessageFont(dpi_, true);
        head_ = child(L"STATIC", headline(cmp_).c_str(), SS_LEFT | SS_NOPREFIX, 0);
        info_ = child(L"STATIC", infoText().c_str(), SS_LEFT | SS_NOPREFIX, 0);
        const std::wstring warnings = warningText();
        warn_ = child(L"STATIC", warnings.c_str(), SS_LEFT | SS_NOPREFIX, 0);
        if (warnings.empty()) ShowWindow(warn_, SW_HIDE);
        list_ = createReportList(hwnd_, kIdList,
                                 {{L"Result", 105}, {L"Item", 215}, {L"Component", 185}, {L"Older", 150}, {L"Newer", 150}, {L"Change", 120}}, dpi_);
        ShowWindow(list_, SW_SHOW);
        ListView_SetExtendedListViewStyleEx(list_, LVS_EX_GRIDLINES, 0);  // Header rows read better without grid lines.
        details_ = child(L"EDIT", L"", ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_VSCROLL | WS_TABSTOP, kIdDetails, WS_EX_CLIENTEDGE);
        exportHtml_ = child(L"BUTTON", L"Export &HTML...", BS_PUSHBUTTON | WS_TABSTOP, kIdExportHtml);
        exportText_ = child(L"BUTTON", L"Export &Text...", BS_PUSHBUTTON | WS_TABSTOP, kIdExportText);
        close_ = child(L"BUTTON", L"&Close", BS_PUSHBUTTON | WS_TABSTOP, kIdClose);
        for (HWND w : {info_, warn_, list_, details_, exportHtml_, exportText_, close_}) SendMessageW(w, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        SendMessageW(head_, WM_SETFONT, reinterpret_cast<WPARAM>(bold_), TRUE);
        populate();
        layout();
    }

    std::wstring warningText() const {
        if (cmp_.warnings.empty()) return {};
        std::vector<std::wstring> lines;
        for (const std::wstring& w : cmp_.warnings) lines.push_back(L"! " + w);
        return L"Read with care:\r\n" + join(lines, L"\r\n");
    }

    // Group headers are ordinary rows drawn bold on a tint (see onCustomDraw): the list view's own
    // group mode needs a newer common-controls setup than every system gives us, and rows read the same.
    static constexpr LPARAM kHeaderBase = -1000;
    static bool isHeader(LPARAM param) { return param <= kHeaderBase; }

    void populate() {
        ListView_DeleteAllItems(list_);
        if (cmp_.changes.empty()) {
            addRow(list_, {L"Same", L"Nothing differs in the values that were compared", L"", L"", L"", L""}, -1, -1);
            return;
        }
        std::size_t i = 0;
        while (i < cmp_.changes.size()) {
            std::size_t j = i;
            while (j < cmp_.changes.size() && cmp_.changes[j].group == cmp_.changes[i].group) ++j;
            const Group g = cmp_.changes[i].group;
            addRow(list_, {std::wstring(groupTitle(g)) + L" (" + std::to_wstring(j - i) + L")", L"", L"", L"", L"", L""}, -1,
                   kHeaderBase - static_cast<LPARAM>(g));
            for (std::size_t k = i; k < j; ++k) {
                const Change& c = cmp_.changes[k];
                addRow(list_, {verdict(c), c.item, c.subject, c.before, c.after, c.delta}, -1, static_cast<LPARAM>(k));
            }
            i = j;
        }
    }

    void showDetails(LPARAM index) {
        if (index < 0 || static_cast<std::size_t>(index) >= cmp_.changes.size()) {
            SetWindowTextW(details_, L"");
            return;
        }
        const Change& c = cmp_.changes[static_cast<std::size_t>(index)];
        std::wstring t = verdict(c) + L": " + c.item + L"\r\n";
        if (!c.subject.empty()) t += L"Component: " + c.subject + L"\r\n";
        t += L"Older: " + c.before + L"\r\nNewer: " + c.after + L"\r\n";
        if (!c.delta.empty()) t += L"Change: " + c.delta + L"\r\n";
        if (!c.note.empty()) t += L"\r\n" + c.note + L"\r\n";
        SetWindowTextW(details_, t.c_str());
    }

    // A header row spans every column, so its title is never cut off by the first column's width.
    LRESULT drawHeaderRow(NMLVCUSTOMDRAW* cd) {
        RECT rc{};
        if (!ListView_GetItemRect(list_, static_cast<int>(cd->nmcd.dwItemSpec), &rc, LVIR_BOUNDS)) return CDRF_DODEFAULT;
        HBRUSH tint = CreateSolidBrush(RGB(228, 235, 245));
        FillRect(cd->nmcd.hdc, &rc, tint);
        DeleteObject(tint);
        wchar_t text[128] = L"";
        ListView_GetItemText(list_, static_cast<int>(cd->nmcd.dwItemSpec), 0, text, 128);
        HGDIOBJ old = SelectObject(cd->nmcd.hdc, bold_);
        SetBkMode(cd->nmcd.hdc, TRANSPARENT);
        SetTextColor(cd->nmcd.hdc, GetSysColor(COLOR_WINDOWTEXT));
        rc.left += scale(6);
        DrawTextW(cd->nmcd.hdc, text, -1, &rc, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(cd->nmcd.hdc, old);
        return CDRF_SKIPDEFAULT;
    }

    LRESULT onCustomDraw(NMLVCUSTOMDRAW* cd) {
        switch (cd->nmcd.dwDrawStage) {
            case CDDS_PREPAINT: return CDRF_NOTIFYITEMDRAW;
            case CDDS_ITEMPREPAINT:
                if (isHeader(cd->nmcd.lItemlParam)) return drawHeaderRow(cd);
                return CDRF_NOTIFYSUBITEMDRAW;
            case CDDS_ITEMPREPAINT | CDDS_SUBITEM: {
                const LPARAM param = cd->nmcd.lItemlParam;
                cd->clrText = GetSysColor(COLOR_WINDOWTEXT);  // The colours persist from cell to cell: always set them.
                SelectObject(cd->nmcd.hdc, font_);
                const auto index = static_cast<std::size_t>(param);
                if (param < 0 || index >= cmp_.changes.size()) return CDRF_NEWFONT;
                const Change& c = cmp_.changes[index];
                const bool strong = cd->iSubItem == 0 || cd->iSubItem == 5;
                if (c.direction != Direction::Neutral && strong) {
                    cd->clrText = c.direction == Direction::Worse ? kWorseColor : kBetterColor;
                    SelectObject(cd->nmcd.hdc, bold_);
                } else if (!c.notable) {
                    cd->clrText = kMinorColor;
                }
                return CDRF_NEWFONT;
            }
            default: return CDRF_DODEFAULT;
        }
    }

    static int textHeight(HWND w, HFONT f, const std::wstring& text, int width) {
        HDC dc = GetDC(w);
        HGDIOBJ old = SelectObject(dc, f);
        RECT rc{0, 0, width, 0};
        DrawTextW(dc, text.c_str(), -1, &rc, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        SelectObject(dc, old);
        ReleaseDC(w, dc);
        return rc.bottom - rc.top;
    }

    void layout() {
        if (!list_) return;
        RECT rc;
        GetClientRect(hwnd_, &rc);
        const int m = scale(10), gap = scale(6), w = rc.right - 2 * m;
        const int btnH = scale(26), btnW = scale(112);
        int y = m;
        const int headH = std::max(textHeight(head_, bold_, headline(cmp_), w), scale(18));
        MoveWindow(head_, m, y, w, headH, TRUE);
        y += headH + gap;
        const int infoH = textHeight(info_, font_, infoText(), w);
        MoveWindow(info_, m, y, w, infoH, TRUE);
        y += infoH + gap;
        const std::wstring warnings = warningText();
        if (!warnings.empty()) {
            const int warnH = textHeight(warn_, font_, warnings, w);
            MoveWindow(warn_, m, y, w, warnH, TRUE);
            y += warnH + gap;
        }
        const int bottom = rc.bottom - m;
        MoveWindow(close_, rc.right - m - btnW, bottom - btnH, btnW, btnH, TRUE);
        MoveWindow(exportText_, rc.right - m - 2 * btnW - gap, bottom - btnH, btnW, btnH, TRUE);
        MoveWindow(exportHtml_, rc.right - m - 3 * btnW - 2 * gap, bottom - btnH, btnW, btnH, TRUE);
        const int detailsH = scale(110);
        const int detailsY = bottom - btnH - gap - detailsH;
        MoveWindow(details_, m, detailsY, w, detailsH, TRUE);
        MoveWindow(list_, m, y, w, std::max(scale(80), detailsY - gap - y), TRUE);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }

    void applyDpi(int dpi, const RECT* suggested) {
        if (dpi <= 0) return;
        const int old = dpi_;
        dpi_ = dpi;
        if (font_) DeleteObject(font_);
        if (bold_) DeleteObject(bold_);
        font_ = platform::createMessageFont(dpi_);
        bold_ = platform::createMessageFont(dpi_, true);
        if (list_) {
            for (HWND w : {info_, warn_, list_, details_, exportHtml_, exportText_, close_}) SendMessageW(w, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
            SendMessageW(head_, WM_SETFONT, reinterpret_cast<WPARAM>(bold_), TRUE);
            for (int i = 0; i < 6; ++i) ListView_SetColumnWidth(list_, i, MulDiv(ListView_GetColumnWidth(list_, i), dpi_, old));
        }
        if (suggested)
            SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top, suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        layout();
    }

    void exportTo(OutputKind kind) {
        const bool html = kind == OutputKind::Html;
        const std::wstring ext = html ? L"html" : L"txt";
        std::array<wchar_t, 1024> file{};
        const std::wstring suggested = suggestedComparisonFileName(cmp_, ext);
        suggested.copy(file.data(), file.size() - 1);
        const wchar_t* filter = html ? L"HTML (*.html)\0*.html;*.htm\0\0" : L"Text (*.txt)\0*.txt\0\0";
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = hwnd_;
        ofn.lpstrFilter = filter;
        ofn.lpstrFile = file.data();
        ofn.nMaxFile = static_cast<DWORD>(file.size());
        ofn.lpstrDefExt = ext.c_str();
        ofn.lpstrTitle = L"Save comparison";
        ofn.Flags = OFN_EXPLORER | OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_ENABLESIZING;
        if (!GetSaveFileNameW(&ofn)) return;
        const std::wstring path = file.data();
        const DWORD error = writeComparisonFile(path, cmp_, kind);
        if (error != 0) {
            const std::wstring message = L"The comparison could not be saved to:\n" + path + L"\n\n" + platform::win32ErrorMessage(error);
            MessageBoxW(hwnd_, message.c_str(), PCHC_PRODUCT_WNAME, MB_OK | MB_ICONERROR);
        }
    }
};

std::optional<std::wstring> pickReport(HWND owner, const wchar_t* title) {
    std::array<wchar_t, 1024> file{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = L"PC Health Check reports (*.json)\0*.json\0All files (*.*)\0*.*\0\0";
    ofn.lpstrFile = file.data();
    ofn.nMaxFile = static_cast<DWORD>(file.size());
    ofn.lpstrTitle = title;
    ofn.Flags = OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_HIDEREADONLY | OFN_ENABLESIZING;
    if (!GetOpenFileNameW(&ofn)) return std::nullopt;
    return std::wstring(file.data());
}

void fail(HWND owner, const std::wstring& reason) {
    MessageBoxW(owner, reason.c_str(), L"Compare Reports - " PCHC_PRODUCT_WNAME, MB_OK | MB_ICONWARNING);
}

}  // namespace

bool showCompareWindow(HINSTANCE instance, HWND owner, Comparison comparison, bool quitOnClose) {
    auto window = std::make_unique<CompareWindow>(std::move(comparison), quitOnClose);
    if (!window->create(instance, owner)) return false;
    window.release();  // Owned by its HWND from here on (deleted in WM_NCDESTROY).
    return true;
}

void compareReportsFromDialogs(HWND owner) {
    const auto first = pickReport(owner, L"Compare reports - choose the first saved report (JSON)");
    if (!first) return;
    const auto second = pickReport(owner, L"Compare reports - choose the second saved report (JSON)");
    if (!second) return;
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    auto result = compareReportFiles(*first, *second);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    if (!result) return fail(owner, result.error());
    if (!showCompareWindow(GetModuleHandleW(nullptr), owner, std::move(*result), false)) fail(owner, L"The comparison window could not be created.");
}

std::optional<std::wstring> pickReportFile(HWND owner, const wchar_t* title) { return pickReport(owner, title); }

void compareWithCurrent(HWND owner, const Report& current) {
    const auto saved = pickReport(owner, L"Compare with current results - choose a saved report (JSON)");
    if (!saved) return;
    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    const auto report = loadReportFile(*saved);
    SetCursor(LoadCursorW(nullptr, IDC_ARROW));
    if (!report) return fail(owner, report.error());
    Comparison c = compare::compareReports(*report, fileNameOf(*saved), current, L"Current results (not saved)");
    if (!showCompareWindow(GetModuleHandleW(nullptr), owner, std::move(c), false)) fail(owner, L"The comparison window could not be created.");
}

}  // namespace pchc::ui
