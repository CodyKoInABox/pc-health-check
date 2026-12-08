// Optional vendor libraries (nvml.dll, atiadlxx.dll, ...) are loaded at run time so the exe
// still starts on machines without them, and a missing library becomes "unavailable".
#pragma once

#include <windows.h>

#include <string_view>

#include "core/result.h"

namespace pchc::platform {

class DynamicLibrary {
public:
    DynamicLibrary() = default;
    ~DynamicLibrary() { reset(); }
    DynamicLibrary(const DynamicLibrary&) = delete;
    DynamicLibrary& operator=(const DynamicLibrary&) = delete;
    DynamicLibrary(DynamicLibrary&& o) noexcept : module_(o.module_) { o.module_ = nullptr; }
    DynamicLibrary& operator=(DynamicLibrary&& o) noexcept {
        if (this != &o) {
            reset();
            module_ = o.module_;
            o.module_ = nullptr;
        }
        return *this;
    }

    // Loads a library by bare file name from the Windows System32 directory only. Paths are
    // rejected, and the app directory / current directory / PATH are never searched, so a
    // DLL planted next to a downloaded exe cannot be picked up.
    static Result<DynamicLibrary> loadSystem(std::wstring_view fileName);

    // Loads a library installed under the 64-bit Program Files folder (read from HKLM, not the
    // environment), e.g. L"NVIDIA Corporation\\NVSMI\\nvml.dll". The relative path may not
    // climb out ("..") or be absolute. Its own imports resolve from its folder and System32.
    static Result<DynamicLibrary> loadFromProgramFiles(std::wstring_view relativePath);

    // Typed export lookup; nullptr when the export is missing (older driver version...).
    template <class Fn>
    Fn proc(const char* name) const {
        return reinterpret_cast<Fn>(reinterpret_cast<void*>(rawProc(name)));
    }

    HMODULE handle() const { return module_; }
    explicit operator bool() const { return module_ != nullptr; }

private:
    FARPROC rawProc(const char* name) const { return module_ ? GetProcAddress(module_, name) : nullptr; }
    void reset() {
        if (module_) FreeLibrary(module_);
        module_ = nullptr;
    }
    HMODULE module_ = nullptr;
};

}  // namespace pchc::platform
