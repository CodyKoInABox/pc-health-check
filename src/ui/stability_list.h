// The Stability tab: a dense, newest-first list of stability events and crash dumps.
#pragma once

#include <windows.h>

#include <string>

#include "core/model.h"

namespace pchc::ui {

HWND createStabilityList(HWND parent, int id, int dpi);
// Fills the list; each row's lParam is the component index, or -1 when there is none.
void populateStabilityList(HWND list, const Report& report);
// Details-pane text before anything is selected.
const wchar_t* stabilityDetailsHint();
// Details-pane text for a row's lParam.
std::wstring describeStabilityRow(const Report& report, LPARAM param);

}  // namespace pchc::ui
