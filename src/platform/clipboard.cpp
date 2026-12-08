#include "platform/clipboard.h"

namespace pchc::platform {

bool setClipboardText(HWND owner, std::string_view utf8) {
    const int wide = utf8.empty() ? 0
                                  : MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, (static_cast<SIZE_T>(wide) + 1) * sizeof(wchar_t));
    if (!mem) return false;
    auto* dst = static_cast<wchar_t*>(GlobalLock(mem));
    if (!dst) {
        GlobalFree(mem);
        return false;
    }
    if (wide > 0) MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), dst, wide);
    dst[wide] = L'\0';
    GlobalUnlock(mem);

    bool ok = false;
    if (OpenClipboard(owner)) {
        // On success the system owns `mem`; on any failure we must free it ourselves.
        ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, mem) != nullptr;
        CloseClipboard();
    }
    if (!ok) GlobalFree(mem);
    return ok;
}

}  // namespace pchc::platform
