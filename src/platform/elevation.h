#pragma once

#include <windows.h>

namespace pchc::platform {

// True when the process token is elevated (running as administrator).
bool isProcessElevated();

enum class RelaunchResult { Started, Declined, Failed };

// Starts a new elevated instance of this exe through the UAC prompt ("runas").
// Only ever called from an explicit user action.
RelaunchResult relaunchElevated(HWND owner);

}  // namespace pchc::platform
