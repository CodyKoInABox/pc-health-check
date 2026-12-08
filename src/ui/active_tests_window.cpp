#include "ui/active_tests_window.h"

#include <commctrl.h>

#include <algorithm>
#include <atomic>
#include <iterator>
#include <string>

#include "core/active/active_report.h"
#include "core/active/memory_patterns.h"
#include "core/rules/rules.h"
#include "platform/active_tests.h"
#include "platform/dpi.h"
#include "platform/thread.h"

namespace pchc::ui {
namespace {

constexpr wchar_t kClass[] = L"PcHealthCheckActiveTests";
constexpr UINT WM_APP_TEST_PROGRESS = WM_APP + 20;
constexpr UINT WM_APP_TEST_DONE = WM_APP + 21;
constexpr int kBarRange = 1000;

enum Id : int {
    kIdCpuDuration = 400,
    kIdCpuRun,
    kIdCpuBar,
    kIdMemRun,
    kIdMemBar,
    kIdDiskSize,
    kIdDiskRaw,
    kIdDiskRun,
    kIdDiskBar,
    kIdStatus,
    kIdLog,
    kIdCancelTest,
    kIdClose = IDCANCEL,  // Esc and the window's close box.
};

enum class Kind { None, Cpu, Memory, Disk };

constexpr double kCpuChoices[] = {30, 60, 120, 300};
constexpr const wchar_t* kCpuChoiceNames[] = {L"30 seconds", L"60 seconds", L"2 minutes", L"5 minutes"};
constexpr std::uint64_t kDiskChoices[] = {256ull << 20, 1024ull << 20, 4096ull << 20};
constexpr const wchar_t* kDiskChoiceNames[] = {L"256 MB", L"1 GB", L"4 GB"};

std::wstring mbText(std::uint64_t bytes) { return std::to_wstring(bytes / active::kMiB) + L" MB"; }

std::wstring clockText() {
    SYSTEMTIME t;
    GetLocalTime(&t);
    wchar_t buf[16];
    swprintf(buf, 16, L"[%02u:%02u:%02u] ", t.wHour, t.wMinute, t.wSecond);
    return buf;
}

class ActiveTestsWindow {
public:
    ActiveTestsWindow(HWND owner, bool elevated, int dpi) : owner_(owner), elevated_(elevated), dpi_(dpi) {}
    ~ActiveTestsWindow() {
        cancel_ = true;
        worker_.join();
        if (font_) DeleteObject(font_);
    }

    std::vector<ActiveTestResult> run() {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof wc;
        wc.lpfnWndProc = &ActiveTestsWindow::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        wc.lpszClassName = kClass;
        RegisterClassExW(&wc);  // Fails harmlessly when already registered.

        const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
        const DWORD exStyle = WS_EX_DLGMODALFRAME;
        RECT rc{0, 0, s(620), s(636)};
        AdjustWindowRectEx(&rc, style, FALSE, exStyle);
        RECT ownerRc;
        GetWindowRect(owner_, &ownerRc);
        const int w = rc.right - rc.left, h = rc.bottom - rc.top;
        const int x = ownerRc.left + ((ownerRc.right - ownerRc.left) - w) / 2;
        const int y = ownerRc.top + std::max(0L, ((ownerRc.bottom - ownerRc.top) - h) / 2);
        hwnd_ = CreateWindowExW(exStyle, kClass, L"Active Tests (optional)", style, x, std::max(0, y), w, h, owner_, nullptr,
                                GetModuleHandleW(nullptr), this);
        if (!hwnd_) return {};
        EnableWindow(owner_, FALSE);
        ShowWindow(hwnd_, SW_SHOW);

        MSG msg;
        while (!done_) {
            const BOOL got = GetMessageW(&msg, nullptr, 0, 0);
            if (got <= 0) {
                if (got == 0) PostQuitMessage(static_cast<int>(msg.wParam));  // Leave WM_QUIT for the main loop.
                break;
            }
            if (!IsDialogMessageW(hwnd_, &msg)) {
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
        }
        cancel_ = true;
        worker_.join();
        takeResult();
        EnableWindow(owner_, TRUE);  // Before destroying, so focus returns to the main window.
        SetActiveWindow(owner_);
        DestroyWindow(hwnd_);
        return std::move(results_);
    }

private:
    int s(int px) const { return MulDiv(px, dpi_, 96); }

    static LRESULT CALLBACK wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* self = static_cast<ActiveTestsWindow*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            self->hwnd_ = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<ActiveTestsWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        return self ? self->handle(msg, wp, lp) : DefWindowProcW(hwnd, msg, wp, lp);
    }

    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
            case WM_CREATE: createChildren(); return 0;
            case WM_COMMAND: onCommand(LOWORD(wp)); return 0;
            case WM_CLOSE: onCommand(kIdClose); return 0;
            case WM_APP_TEST_PROGRESS: onProgress(); return 0;
            case WM_APP_TEST_DONE: onDone(); return 0;
            default: return DefWindowProcW(hwnd_, msg, wp, lp);
        }
    }

    HWND child(const wchar_t* cls, const wchar_t* text, DWORD style, int id, int x, int y, int w, int h, DWORD ex = 0) {
        return CreateWindowExW(ex, cls, text, WS_CHILD | WS_VISIBLE | style, s(x), s(y), s(w), s(h), hwnd_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    }
    HWND label(const std::wstring& text, int x, int y, int w, int h) { return child(WC_STATICW, text.c_str(), 0, -1, x, y, w, h); }
    HWND group(const wchar_t* title, int y, int h) { return child(WC_BUTTONW, title, BS_GROUPBOX, -1, 10, y, 600, h); }
    HWND bar(int id, int y) {
        HWND b = child(PROGRESS_CLASSW, L"", PBS_SMOOTH, id, 190, y + 2, 296, 18);
        SendMessageW(b, PBM_SETRANGE32, 0, kBarRange);
        return b;
    }
    HWND button(const wchar_t* text, int id, int x, int y, DWORD extra = 0) {
        return child(WC_BUTTONW, text, WS_TABSTOP | extra, id, x, y, 100, 25);
    }
    HWND combo(int id, int x, int y, std::initializer_list<const wchar_t*> items, int selected) {
        HWND c = child(WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, id, x, y, 92, 200);
        for (const wchar_t* i : items) SendMessageW(c, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(i));
        SendMessageW(c, CB_SETCURSEL, static_cast<WPARAM>(selected), 0);
        return c;
    }

    void createChildren() {
        font_ = platform::createMessageFont(dpi_);
        memoryBytes_ = active::memoryTestBytes(platform::availablePhysicalMemory());
        temp_ = platform::tempFolder();

        label(L"Optional tests that put the computer under load. They are never part of the check-up, change nothing on "
              L"the PC, each one stops at a time limit, and you can cancel them at any time. Results are added to the "
              L"report, marked \"Active test\".",
              12, 10, 596, 46);

        int y = 62;
        group(L"CPU sustained load", y, 92);
        label(L"Runs a fixed calculation on all " + std::to_wstring(platform::logicalProcessorCount()) +
                  L" logical processors and checks every result against its known answer, while watching the clock, "
                  L"Windows' performance limit and the motherboard temperature sensors.",
              22, y + 18, 580, 32);
        label(L"Duration:", 22, y + 61, 60, 18);
        cpuDuration_ = combo(kIdCpuDuration, 84, y + 58, {kCpuChoiceNames[0], kCpuChoiceNames[1], kCpuChoiceNames[2], kCpuChoiceNames[3]}, 1);
        cpuBar_ = bar(kIdCpuBar, y + 58);
        cpuRun_ = button(L"Run...", kIdCpuRun, 500, y + 56);

        y = 162;
        group(L"Memory pattern test (user space)", y, 92);
        label(memoryBytes_ ? L"Writes test patterns into " + mbText(memoryBytes_) +
                                 L" of free memory (half of what is available, at most 4 GB) and reads them back. Only this "
                                 L"program's memory is tested: not a replacement for Windows Memory Diagnostic or MemTest86."
                           : std::wstring(L"Not enough free memory to run this test (it needs more than 1 GB available)."),
              22, y + 18, 580, 32);
        memBar_ = bar(kIdMemBar, y + 58);
        memRun_ = button(L"Run...", kIdMemRun, 500, y + 56, memoryBytes_ ? 0 : WS_DISABLED);

        y = 262;
        group(L"Disk read speed", y, 118);
        label(L"Creates one temporary file in " + temp_ +
                  L", reads it back sequentially and at random 4 KB positions without the Windows cache, then deletes it. "
                  L"Nothing else is written.",
              22, y + 18, 580, 32);
        label(L"Test file:", 22, y + 61, 60, 18);
        diskSize_ = combo(kIdDiskSize, 84, y + 58, {kDiskChoiceNames[0], kDiskChoiceNames[1], kDiskChoiceNames[2]}, 1);
        diskBar_ = bar(kIdDiskBar, y + 58);
        diskRun_ = button(L"Run...", kIdDiskRun, 500, y + 56);
        diskRaw_ = child(WC_BUTTONW,
                         elevated_ ? L"Also read the start of the volume directly (read-only)"
                                   : L"Also read the start of the volume directly (read-only; needs administrator)",
                         BS_AUTOCHECKBOX | WS_TABSTOP, kIdDiskRaw, 22, y + 90, 560, 20);

        y = 388;
        group(L"Graphics card", y, 44);
        label(L"No GPU stress test in this version (planned). The GPU tab shows its sensors and driver.", 22, y + 18, 580, 18);

        status_ = label(L"Ready. Choose a test and press Run.", 12, 442, 596, 18);
        log_ = child(WC_EDITW, L"", WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | WS_TABSTOP, kIdLog, 10, 464, 600, 132,
                     WS_EX_CLIENTEDGE);
        SendMessageW(log_, EM_SETLIMITTEXT, 0, 0);
        cancelTest_ = button(L"Cancel test", kIdCancelTest, 400, 604, WS_DISABLED);
        close_ = button(L"Close", kIdClose, 510, 604, BS_DEFPUSHBUTTON);

        EnumChildWindows(
            hwnd_,
            [](HWND c, LPARAM f) -> BOOL {
                SendMessageW(c, WM_SETFONT, static_cast<WPARAM>(f), TRUE);
                return TRUE;
            },
            reinterpret_cast<LPARAM>(font_));
        SetFocus(cpuRun_);
    }

    void appendLog(const std::wstring& line) {
        const std::wstring text = clockText() + line + L"\r\n";
        const int end = GetWindowTextLengthW(log_);
        SendMessageW(log_, EM_SETSEL, static_cast<WPARAM>(end), static_cast<LPARAM>(end));
        SendMessageW(log_, EM_REPLACESEL, FALSE, reinterpret_cast<LPARAM>(text.c_str()));
    }

    // Selected index of a combo, or `fallback` when nothing valid is selected.
    static std::size_t selection(HWND combo, std::size_t count, std::size_t fallback) {
        const LRESULT i = SendMessageW(combo, CB_GETCURSEL, 0, 0);
        return i >= 0 && static_cast<std::size_t>(i) < count ? static_cast<std::size_t>(i) : fallback;
    }
    double cpuSeconds() const { return kCpuChoices[selection(cpuDuration_, std::size(kCpuChoices), 1)]; }
    std::uint64_t diskBytes() const { return kDiskChoices[selection(diskSize_, std::size(kDiskChoices), 1)]; }

    std::wstring confirmation(Kind k) const {
        switch (k) {
            case Kind::Cpu: {
                const std::wstring d = kCpuChoiceNames[selection(cpuDuration_, std::size(kCpuChoices), 1)];
                return L"CPU sustained load\n\nWhat it does: runs a fixed calculation on all " + std::to_wstring(platform::logicalProcessorCount()) +
                       L" logical processors for " + d +
                       L" and checks every result against its known answer. A wrong answer means the processor made a "
                       L"computation error (an unstable processor, overclock, power delivery or cooling).\n\n"
                       L"What to expect: full processor load for the whole time. The computer gets warm, fans get louder, "
                       L"and a laptop on battery drains faster. Other programs run slower.\n\n"
                       L"Safety: nothing on the PC is changed and no files are written. The test stops after " + d +
                       L" (hard limit 5 minutes) and earlier if a motherboard temperature sensor nears its critical limit. "
                       L"You can cancel at any time; it stops within about a second.\n\n"
                       L"The processor's own (die) temperature cannot be read without installing a driver, which this tool "
                       L"never does; only the motherboard's ACPI thermal zones are watched, if Windows exposes them.\n\n"
                       L"Start the CPU test now?";
            }
            case Kind::Memory:
                return L"Memory pattern test (user space)\n\nWhat it does: takes " + mbText(memoryBytes_) +
                       L" of free memory (half of what is available, at most 4 GB, leaving at least 1 GB to Windows), "
                       L"writes walking-ones, walking-zeros, address-in-address and random patterns into it and reads "
                       L"every word back. Any difference is a real memory error.\n\n"
                       L"What to expect: usually under a minute (hard limit 10 minutes). Other programs may slow down "
                       L"while it runs; little extra heat.\n\n"
                       L"Limits: only the memory Windows gives to this program is tested. Memory used by Windows and other "
                       L"programs is not, so this is not a replacement for Windows Memory Diagnostic or MemTest86, which "
                       L"test nearly all memory before Windows starts.\n\n"
                       L"Safety: only this program's own memory is written; it is released afterwards. You can cancel at "
                       L"any time.\n\nStart the memory test now?";
            case Kind::Disk: {
                const std::wstring size = kDiskChoiceNames[selection(diskSize_, std::size(kDiskChoices), 1)];
                std::wstring t = L"Disk read speed\n\nWhat it does: creates one temporary file of " + size + L" in\n" + temp_ +
                                 L"\nreads it back sequentially and at random 4 KB positions, bypassing the Windows cache, "
                                 L"and deletes it at the end (Windows deletes it even if the program is closed). ";
                if (SendMessageW(diskRaw_, BM_GETCHECK, 0, 0) == BST_CHECKED)
                    t += L"It also reads the first " + size + L" of that volume directly, opened read-only. ";
                t += L"Nothing else on the disk is written or changed. The test needs the file size plus 10 % of the disk "
                     L"(at least 2 GB) free.\n\n"
                     L"What to expect: from about 15 seconds to a few minutes depending on the drive (hard limit 5 "
                     L"minutes). The disk is busy meanwhile; writing the file once adds no meaningful SSD wear.\n\n"
                     L"You can cancel at any time.\n\nStart the disk test now?";
                return t;
            }
            case Kind::None: break;
        }
        return {};
    }

    void onCommand(int id) {
        switch (id) {
            case kIdCpuRun: start(Kind::Cpu); break;
            case kIdMemRun: start(Kind::Memory); break;
            case kIdDiskRun: start(Kind::Disk); break;
            case kIdCancelTest: cancel(); break;
            case kIdClose:
                if (running_ != Kind::None) {
                    closeWhenDone_ = true;
                    cancel();
                } else {
                    done_ = true;
                }
                break;
            default: break;
        }
    }

    void cancel() {
        if (running_ == Kind::None) return;
        cancel_ = true;
        EnableWindow(cancelTest_, FALSE);
        SetWindowTextW(status_, L"Cancelling...");
        appendLog(L"Cancel requested.");
    }

    void setRunning(Kind k) {
        running_ = k;
        const bool idle = k == Kind::None;
        for (HWND c : {cpuRun_, diskRun_, cpuDuration_, diskSize_, diskRaw_}) EnableWindow(c, idle);
        EnableWindow(memRun_, idle && memoryBytes_ != 0);
        EnableWindow(cancelTest_, !idle);
        if (!idle) SetFocus(cancelTest_);
    }

    HWND barFor(Kind k) const { return k == Kind::Cpu ? cpuBar_ : k == Kind::Memory ? memBar_ : diskBar_; }

    void start(Kind k) {
        if (running_ != Kind::None) return;
        if (MessageBoxW(hwnd_, confirmation(k).c_str(), L"Active Tests (optional)", MB_OKCANCEL | MB_ICONWARNING | MB_DEFBUTTON2) != IDOK)
            return;
        worker_.join();
        cancel_ = false;
        posted_ = false;
        SendMessageW(barFor(k), PBM_SETPOS, 0, 0);
        setRunning(k);
        const double seconds = cpuSeconds();
        platform::DiskTestOptions disk;
        disk.fileBytes = diskBytes();
        disk.rawVolume = SendMessageW(diskRaw_, BM_GETCHECK, 0, 0) == BST_CHECKED;
        disk.elevated = elevated_;
        appendLog(k == Kind::Cpu ? L"CPU sustained load started." : k == Kind::Memory ? L"Memory pattern test started." : L"Disk read test started.");
        const bool ok = worker_.start([this, k, seconds, disk] {
            platform::TestHooks hooks;
            hooks.cancelled = [this] { return cancel_.load(); };
            hooks.progress = [this](double f, const std::wstring& text) {
                {
                    platform::ScopedLock lock(lock_);
                    fraction_ = f;
                    statusText_ = text;
                }
                post();
            };
            hooks.log = [this](const std::wstring& line) {
                {
                    platform::ScopedLock lock(lock_);
                    pendingLog_.push_back(line);
                }
                post();
            };
            ActiveTestResult result;
            if (k == Kind::Cpu) {
                const auto r = platform::runCpuLoad(seconds, hooks);
                result = {active::cpuLoadComponent(r), active::cpuLoadRun(r)};
            } else if (k == Kind::Memory) {
                const auto r = platform::runMemoryTest(0, hooks);
                result = {active::memoryTestComponent(r), active::memoryTestRun(r)};
            } else {
                const auto r = platform::runDiskReadTest(disk, hooks);
                result = {active::diskReadComponent(r), active::diskReadRun(r)};
            }
            {
                platform::ScopedLock lock(lock_);
                pending_ = std::move(result);
                hasPending_ = true;
            }
            PostMessageW(hwnd_, WM_APP_TEST_DONE, 0, 0);
        });
        if (!ok) {
            appendLog(L"Could not start the test thread.");
            setRunning(Kind::None);
        }
    }

    void post() {
        if (!posted_.exchange(true)) PostMessageW(hwnd_, WM_APP_TEST_PROGRESS, 0, 0);
    }

    void onProgress() {
        posted_ = false;
        double f;
        std::wstring text;
        std::vector<std::wstring> lines;
        {
            platform::ScopedLock lock(lock_);
            f = fraction_;
            text = statusText_;
            lines.swap(pendingLog_);
        }
        if (running_ != Kind::None) SendMessageW(barFor(running_), PBM_SETPOS, static_cast<WPARAM>(f * kBarRange), 0);
        if (!text.empty()) SetWindowTextW(status_, text.c_str());
        for (const std::wstring& l : lines) appendLog(l);
    }

    bool takeResult() {
        platform::ScopedLock lock(lock_);
        if (!hasPending_) return false;
        hasPending_ = false;
        results_.push_back(std::move(pending_));
        return true;
    }

    void onDone() {
        worker_.join();
        onProgress();
        if (takeResult()) {
            const ActiveTestResult& r = results_.back();
            appendLog(r.second.name + L": " + r.second.message);
            Report one;
            one.components.push_back(r.first);
            for (const Finding& f : rules::evaluateRules(one))
                if (active::isActiveTestFinding(f)) appendLog(L"  " + std::wstring(toString(f.status)) + L": " + f.title);
            appendLog(L"The result will be added to the report when you close this window.");
            SetWindowTextW(status_, (r.second.name + L": " + r.second.message).c_str());
        }
        const Kind finished = running_;
        setRunning(Kind::None);
        SendMessageW(barFor(finished), PBM_SETPOS, kBarRange, 0);
        SetFocus(finished == Kind::Cpu ? cpuRun_ : finished == Kind::Memory ? memRun_ : diskRun_);
        if (closeWhenDone_) done_ = true;
    }

    HWND owner_;
    bool elevated_;
    int dpi_;
    HWND hwnd_ = nullptr;
    HFONT font_ = nullptr;
    HWND cpuDuration_ = nullptr, cpuBar_ = nullptr, cpuRun_ = nullptr;
    HWND memBar_ = nullptr, memRun_ = nullptr;
    HWND diskSize_ = nullptr, diskBar_ = nullptr, diskRun_ = nullptr, diskRaw_ = nullptr;
    HWND status_ = nullptr, log_ = nullptr, cancelTest_ = nullptr, close_ = nullptr;
    std::uint64_t memoryBytes_ = 0;
    std::wstring temp_;

    Kind running_ = Kind::None;
    bool done_ = false;
    bool closeWhenDone_ = false;
    std::vector<ActiveTestResult> results_;

    platform::Thread worker_;
    std::atomic<bool> cancel_{false};
    std::atomic<bool> posted_{false};
    platform::SrwLock lock_;
    double fraction_ = 0;
    std::wstring statusText_;
    std::vector<std::wstring> pendingLog_;
    ActiveTestResult pending_;
    bool hasPending_ = false;
};

}  // namespace

std::vector<ActiveTestResult> runActiveTestsWindow(HWND owner, bool elevated, int dpi) {
    ActiveTestsWindow window(owner, elevated, dpi);
    return window.run();
}

}  // namespace pchc::ui
