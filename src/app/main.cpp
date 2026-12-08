// Entry point: process-wide hardening and UI setup, then the main window's message loop.
#include <windows.h>
#include <commctrl.h>

#include <shellapi.h>

#include <string>
#include <vector>

#include "app/resource_ids.h"
#include "app/version.h"
#include "core/compare/cli_args.h"
#include "core/text.h"
#include "ui/compare_files.h"
#include "ui/compare_window.h"
#include "ui/main_window.h"

namespace {

std::vector<std::wstring> commandLineArguments() {
    std::vector<std::wstring> args;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);  // argv[0] is the program.
        LocalFree(argv);
    }
    return args;
}

// The exe is a GUI program, so a command line run has no console of its own. Write to the
// console of the program that started us; failing that to a redirected stderr. Returns false
// when there is nowhere to write.
bool writeOutput(const std::wstring& text) {
    static const bool attached = AttachConsole(ATTACH_PARENT_PROCESS) != 0;
    if (attached) {
        HANDLE out = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (out != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            const bool ok = WriteConsoleW(out, text.c_str(), static_cast<DWORD>(text.size()), &written, nullptr) != 0;
            CloseHandle(out);
            if (ok) return true;
        }
    }
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    if (err && err != INVALID_HANDLE_VALUE) {
        const std::string utf8 = pchc::wideToUtf8(text);
        DWORD written = 0;
        return WriteFile(err, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr) != 0;
    }
    return false;
}

// Message for a person who started the exe from a shortcut: console output would go nowhere.
void tell(const std::wstring& text, UINT icon) {
    if (!writeOutput(text + L"\r\n")) MessageBoxW(nullptr, text.c_str(), PCHC_PRODUCT_WNAME, MB_OK | icon);
}

// `--compare a.json b.json --out result.html`: no window, exit code says what happened.
int runHeadlessCompare(const pchc::compare::CliOptions& options) {
    auto comparison = pchc::ui::compareReportFiles(options.first, options.second);
    if (!comparison) {
        tell(comparison.error(), MB_ICONERROR);
        return 2;
    }
    const auto kind = pchc::compare::outputKindFor(options.outPath);
    if (const DWORD error = pchc::ui::writeComparisonFile(options.outPath, *comparison, *kind)) {
        tell(L"The comparison could not be written to \"" + options.outPath + L"\" (error " + std::to_wstring(error) + L").", MB_ICONERROR);
        return 3;
    }
    tell(pchc::compare::headline(*comparison) + L" Written to " + options.outPath, MB_ICONINFORMATION);
    return 0;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    // A portable exe usually runs from Downloads: never let LoadLibrary pick up DLLs
    // planted next to it. Optional vendor DLLs (NVML, ADLX...) are loaded from System32.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);

    std::wstring cliError;
    const auto cli = pchc::compare::parseCli(commandLineArguments(), cliError);
    if (!cli) {
        tell(cliError + L"\r\n\r\n" + pchc::compare::cliUsage(), MB_ICONERROR);
        return 1;
    }
    if (cli->help) {
        tell(pchc::compare::cliUsage(), MB_ICONINFORMATION);
        return 0;
    }
    if (cli->compare && !cli->outPath.empty()) return runHeadlessCompare(*cli);

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES | ICC_TAB_CLASSES |
                                              ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);

    if (cli->compare) {
        // Started with --compare but no --out: show only the comparison, no diagnosis window.
        auto comparison = pchc::ui::compareReportFiles(cli->first, cli->second);
        if (!comparison) {
            MessageBoxW(nullptr, comparison.error().c_str(), L"Compare Reports - " PCHC_PRODUCT_WNAME, MB_OK | MB_ICONWARNING);
            return 2;
        }
        if (!pchc::ui::showCompareWindow(instance, nullptr, std::move(*comparison), true)) return 1;
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (IsDialogMessageW(GetAncestor(msg.hwnd, GA_ROOT), &msg)) continue;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        return static_cast<int>(msg.wParam);
    }

    pchc::ui::MainWindow window;
    if (!window.create(instance, showCmd, cli->openPath)) return 1;

    HACCEL accelerators = LoadAcceleratorsW(instance, MAKEINTRESOURCEW(IDR_ACCELERATORS));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(window.hwnd(), accelerators, &msg)) continue;
        if (IsDialogMessageW(window.hwnd(), &msg)) continue;  // Tab and Shift+Tab move between the panes and buttons.
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
