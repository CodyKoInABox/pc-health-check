#include "platform/dll.h"

#include <string>

#include "platform/registry.h"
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

Result<DynamicLibrary> DynamicLibrary::loadFromProgramFiles(std::wstring_view relativePath) {
    const std::wstring rel(relativePath);
    if (rel.empty() || rel.front() == L'\\' || rel.front() == L'/' || rel.find(L':') != std::wstring::npos ||
        rel.find(L"..") != std::wstring::npos)
        return Result<DynamicLibrary>::fail(L"Refusing to load \"" + rel + L"\": not a plain path under Program Files");
    auto root = readRegistryString(RegHive::LocalMachine, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion",
                                   L"ProgramFilesDir");
    if (!root || root->empty())
        return Result<DynamicLibrary>::fail(L"The Program Files folder could not be read from the registry: " +
                                            (root ? std::wstring(L"empty value") : root.error()));
    std::wstring full = *root;
    if (full.back() != L'\\') full += L'\\';
    full += rel;
    HMODULE module =
        LoadLibraryExW(full.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!module)
        return Result<DynamicLibrary>::fail(full + L" could not be loaded: " + win32ErrorMessage(GetLastError()));
    DynamicLibrary lib;
    lib.module_ = module;
    return lib;
}

}  // namespace pchc::platform
