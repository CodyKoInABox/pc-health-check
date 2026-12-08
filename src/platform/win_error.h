#pragma once

#include <windows.h>

#include <string>

namespace pchc::platform {

// "Access is denied. (0x5)": the system message for a Win32 error code, plus the code, so
// the report stays useful even when the message text is localized or missing.
std::wstring win32ErrorMessage(DWORD code);

// Same for an HRESULT. WBEM errors get plain-language text first (see core/cim.h), and
// HRESULT_FROM_WIN32 values are described as the Win32 error they wrap.
std::wstring hresultMessage(HRESULT hr);

}  // namespace pchc::platform
