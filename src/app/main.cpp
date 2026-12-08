// Entry point: process-wide hardening and UI setup, then the main window's message loop.
#include <windows.h>
#include <commctrl.h>
#include <uxtheme.h>

#include "app/resource_ids.h"
#include "ui/main_window.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCmd) {
    // A portable exe usually runs from Downloads: never let LoadLibrary pick up DLLs
    // planted next to it. Optional vendor DLLs (NVML, ADLX...) are loaded from System32.
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);

    INITCOMMONCONTROLSEX icc{sizeof(icc), ICC_STANDARD_CLASSES | ICC_WIN95_CLASSES | ICC_TAB_CLASSES |
                                              ICC_PROGRESS_CLASS | ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES};
    InitCommonControlsEx(&icc);
    // Classic (Windows 2000-style) controls inside a normal window frame.
    SetThemeAppProperties(STAP_ALLOW_NONCLIENT);

    pchc::ui::MainWindow window;
    if (!window.create(instance, showCmd)) return 1;

    HACCEL accelerators = LoadAcceleratorsW(instance, MAKEINTRESOURCEW(IDR_ACCELERATORS));
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(window.hwnd(), accelerators, &msg)) continue;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}
