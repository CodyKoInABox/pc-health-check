#pragma once

#include <windows.h>

#include "app/resource_ids.h"

namespace pchc::ui {

// Fills in the large and small class icons from the application icon resource. The loader picks
// the closest frame of the multi-size .ico for the current DPI, so nothing is stretched.
inline void setClassIcons(WNDCLASSEXW& wc, HINSTANCE instance) {
    const auto load = [&](int cx, int cy) {
        return static_cast<HICON>(LoadImageW(instance, MAKEINTRESOURCEW(IDI_APPICON), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR | LR_SHARED));
    };
    wc.hIcon = load(GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON));
    wc.hIconSm = load(GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON));
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
}

}  // namespace pchc::ui
