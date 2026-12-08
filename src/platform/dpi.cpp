#include "platform/dpi.h"

namespace pchc::platform {
namespace {

template <typename Fn>
Fn user32Proc(const char* name) {
    static const HMODULE user32 = GetModuleHandleW(L"user32.dll");
    return reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(user32, name)));
}

int systemDpi() {
    HDC screen = GetDC(nullptr);
    const int dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);
    return dpi > 0 ? dpi : 96;
}

}  // namespace

int windowDpi(HWND hwnd) {
    using Fn = UINT(WINAPI*)(HWND);
    static const Fn getDpiForWindow = user32Proc<Fn>("GetDpiForWindow");
    if (getDpiForWindow && hwnd) {
        if (const UINT dpi = getDpiForWindow(hwnd)) return static_cast<int>(dpi);
    }
    return systemDpi();
}

void enableNonClientDpiScaling(HWND hwnd) {
    using Fn = BOOL(WINAPI*)(HWND);
    static const Fn enable = user32Proc<Fn>("EnableNonClientDpiScaling");
    if (enable) enable(hwnd);
}

HFONT createMessageFont(int dpi, bool bold) {
    using Fn = BOOL(WINAPI*)(UINT, UINT, PVOID, UINT, UINT);
    static const Fn spiForDpi = user32Proc<Fn>("SystemParametersInfoForDpi");

    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    LOGFONTW lf{};
    bool have = false;
    if (spiForDpi) {
        have = spiForDpi(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0, static_cast<UINT>(dpi)) != FALSE;
        if (have) lf = ncm.lfMessageFont;
    }
    if (!have && SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0)) {
        lf = ncm.lfMessageFont;  // Sized for the system DPI.
        lf.lfHeight = MulDiv(lf.lfHeight, dpi, systemDpi());
        have = true;
    }
    if (!have) {  // Should not happen; keep the UI readable anyway.
        lf.lfHeight = -MulDiv(9, dpi, 72);
        wcscpy_s(lf.lfFaceName, L"Segoe UI");
    }
    if (bold) lf.lfWeight = FW_SEMIBOLD;
    lf.lfQuality = CLEARTYPE_NATURAL_QUALITY;
    return CreateFontIndirectW(&lf);
}

RECT adjustedWindowRect(const RECT& client, DWORD style, bool hasMenu, int dpi) {
    using Fn = BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT);
    static const Fn adjustForDpi = user32Proc<Fn>("AdjustWindowRectExForDpi");
    RECT rc = client;
    if (adjustForDpi)
        adjustForDpi(&rc, style, hasMenu, 0, static_cast<UINT>(dpi));
    else
        AdjustWindowRectEx(&rc, style, hasMenu, 0);
    return rc;
}

}  // namespace pchc::platform
