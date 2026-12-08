#pragma once

#include <windows.h>

#include <string_view>

namespace pchc::platform {

// Replaces the clipboard contents with `utf8` as Unicode text. Returns false on failure.
bool setClipboardText(HWND owner, std::string_view utf8);

}  // namespace pchc::platform
