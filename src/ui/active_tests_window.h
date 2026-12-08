// The "Active tests (optional)" window: CPU sustained load, memory pattern test and disk read
// speed, each started on its own after a confirmation, with progress bars, a live log and a
// Cancel button. Modal over the main window. Never part of the check-up.
#pragma once

#include <windows.h>

#include <utility>
#include <vector>

#include "core/model.h"

namespace pchc::ui {

// What one finished (or cancelled) test adds to the report.
using ActiveTestResult = std::pair<Component, CollectorRun>;

// Shows the window and returns once the user closes it; any test still running is cancelled
// first. Returns the results of the tests that ran, in order.
std::vector<ActiveTestResult> runActiveTestsWindow(HWND owner, bool elevated, int dpi);

}  // namespace pchc::ui
