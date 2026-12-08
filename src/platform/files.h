// File output and machine identity helpers.
#pragma once

#include <windows.h>

#include <string>
#include <string_view>

namespace pchc::platform {

// DNS host name of this computer (falls back to the NetBIOS name); empty if unavailable.
std::wstring computerName();

// Writes `bytes` to `path` without ever leaving a half-written file at `path`: the data goes
// to a temporary file next to it, is flushed, then renamed over the target. Returns 0 on
// success or the Win32 error code.
DWORD writeFileAtomically(const std::wstring& path, std::string_view bytes);

}  // namespace pchc::platform
