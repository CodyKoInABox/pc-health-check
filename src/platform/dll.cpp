#include "platform/dll.h"

#include <string>

#include "platform/win_error.h"

namespace pchc::platform {

Result<DynamicLibrary> DynamicLibrary::loadSystem(std::wstring_view fileName) {
    if (fileName.empty() || fileName.find_first_of(L"\\/:") != std::wstring_view::npos)
        return Result<DynamicLibrary>::fail(L"Refusing to load \"" + std::wstring(fileName) +
                                            L"\": only bare System32 file names are allowed");
    const std::wstring name(fileName);
    HMODULE module = LoadLibraryExW(name.c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module)
        return Result<DynamicLibrary>::fail(name + L" could not be loaded from System32: " +
                                            win32ErrorMessage(GetLastError()));
    DynamicLibrary lib;
    lib.module_ = module;
    return lib;
}

}  // namespace pchc::platform
