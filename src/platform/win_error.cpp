#include "platform/win_error.h"

#include "core/cim.h"
#include "core/text.h"

namespace pchc::platform {
namespace {

std::wstring systemMessage(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_ALLOCATE_BUFFER |
                                       FORMAT_MESSAGE_IGNORE_INSERTS,
                                   nullptr, code, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::wstring text;
    if (n != 0 && buffer) text.assign(trim(std::wstring_view(buffer, n)));
    if (buffer) LocalFree(buffer);
    return text;
}

}  // namespace

std::wstring win32ErrorMessage(DWORD code) {
    std::wstring text = systemMessage(code);
    if (text.empty()) text = L"Unknown error";
    return text + L" (" + hex(code) + L")";
}

std::wstring hresultMessage(HRESULT hr) {
    const auto code = static_cast<std::uint32_t>(hr);
    if (const auto wbem = describeWbemError(code)) return *wbem + L" (" + hex(code, 8) + L")";
    if ((code & 0xFFFF0000u) == 0x80070000u) return win32ErrorMessage(code & 0xFFFFu);  // HRESULT_FROM_WIN32
    std::wstring text = systemMessage(code);
    if (text.empty()) text = L"Unknown error";
    return text + L" (" + hex(code, 8) + L")";
}

}  // namespace pchc::platform
