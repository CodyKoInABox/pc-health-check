// The Devices tab: a dense list of present devices grouped by class, with the devices that
// need attention in a group at the top.
#pragma once

#include <windows.h>

#include <string>

#include "core/model.h"

namespace pchc::ui {

// lParam of a group header row. Same scheme as the Summary list (anything <= -2 is a header).
constexpr LPARAM kDevicesGroupHeader = -2;

HWND createDevicesList(HWND parent, int id, int dpi);
// Fills the list; each device row's lParam is its component index.
void populateDevicesList(HWND list, const Report& report);
// Details-pane text before anything is selected.
const wchar_t* devicesDetailsHint();
// Details-pane text for a row's lParam (the hint for a header row).
std::wstring describeDevicesRow(const Report& report, LPARAM param);

}  // namespace pchc::ui
