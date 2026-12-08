#pragma once

#include <windows.h>

#include "core/window_fit.h"

namespace pchc::ui {

// Shrinks and moves `hwnd` so that it lies inside the work area (screen minus taskbar) of the
// monitor it is on. Call once after creation and DPI correction, before showing the window.
inline void fitToWorkArea(HWND hwnd) {
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    RECT rc;
    if (!GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi) || !GetWindowRect(hwnd, &rc)) return;
    const core::Box fitted = core::fitInto({rc.left, rc.top, rc.right, rc.bottom},
                                           {mi.rcWork.left, mi.rcWork.top, mi.rcWork.right, mi.rcWork.bottom});
    SetWindowPos(hwnd, nullptr, fitted.left, fitted.top, fitted.width(), fitted.height(), SWP_NOZORDER | SWP_NOACTIVATE);
}

}  // namespace pchc::ui
