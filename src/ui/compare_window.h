// The Compare window: a summary on top, the differences grouped below with an
// older -> newer -> change layout, and HTML/text export. Worse is red and better is green, and
// the words "Worse"/"Better" are always in the row, so colour is never the only signal.
// Modeless, so the main window keeps working.
#pragma once

#include <windows.h>

#include <optional>
#include <string>

#include "core/compare/diff.h"
#include "core/model.h"

namespace pchc::ui {

// Opens the window for a finished comparison. With `quitOnClose` (command-line start) closing
// it ends the program's message loop. Returns false if the window could not be created.
bool showCompareWindow(HINSTANCE instance, HWND owner, compare::Comparison comparison, bool quitOnClose);

// File > Open / Compare Reports...: the standard Open dialog twice (first and second report),
// then the comparison. Errors are explained in a message box.
void compareReportsFromDialogs(HWND owner);

// File > Compare with Current Results...: one Open dialog for the saved report, compared with
// the results in memory.
void compareWithCurrent(HWND owner, const Report& current);

// The standard Open dialog for one saved JSON report; nullopt when the user cancels.
std::optional<std::wstring> pickReportFile(HWND owner, const wchar_t* title);

}  // namespace pchc::ui
