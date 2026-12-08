// Per-monitor DPI and system UI font helpers.
//
// The per-monitor APIs only exist on Windows 10 1607+, so they are looked up at run time
// and every function degrades to the system-DPI equivalent on older Windows.
#pragma once

#include <windows.h>

namespace pchc::platform {

// DPI of the monitor `hwnd` is on (96 = 100 %). Falls back to the system DPI.
int windowDpi(HWND hwnd);

// Per-monitor (v1) windows must ask for DPI-scaled title bar, menu and scroll bars from
// WM_NCCREATE; per-monitor v2 does it automatically, so this is a no-op there and on older Windows.
void enableNonClientDpiScaling(HWND hwnd);

// The user's message font (Segoe UI 9 pt on Vista and later), scaled for `dpi`.
// The caller owns the returned font and must DeleteObject it. `bold` makes a bold copy.
HFONT createMessageFont(int dpi, bool bold = false);

// Outer window size for a client area of the given size at `dpi`.
RECT adjustedWindowRect(const RECT& client, DWORD style, bool hasMenu, int dpi);

}  // namespace pchc::platform
