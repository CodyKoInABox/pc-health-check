// RAII wrappers for Win32 resources. Move-only; release on scope exit.
#pragma once

#include <windows.h>

#include <utility>

namespace pchc::platform {

// Kernel object handle (files, devices, processes...). Both nullptr and INVALID_HANDLE_VALUE
// count as "no handle", so it works for CreateFile (INVALID_HANDLE_VALUE on failure) and
// for APIs that return nullptr alike.
class UniqueHandle {
public:
    UniqueHandle() = default;
    explicit UniqueHandle(HANDLE h) : h_(valid(h) ? h : nullptr) {}
    ~UniqueHandle() { reset(); }
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;
    UniqueHandle(UniqueHandle&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    UniqueHandle& operator=(UniqueHandle&& o) noexcept {
        if (this != &o) {
            reset();
            h_ = std::exchange(o.h_, nullptr);
        }
        return *this;
    }

    HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }
    void reset(HANDLE h = nullptr) {
        if (h_) CloseHandle(h_);
        h_ = valid(h) ? h : nullptr;
    }
    HANDLE release() { return std::exchange(h_, nullptr); }

private:
    static bool valid(HANDLE h) { return h != nullptr && h != INVALID_HANDLE_VALUE; }
    HANDLE h_ = nullptr;
};

// Registry key handle (HKEY), closed with RegCloseKey. Predefined keys are never closed.
class UniqueRegKey {
public:
    UniqueRegKey() = default;
    explicit UniqueRegKey(HKEY k) : k_(k) {}
    ~UniqueRegKey() { reset(); }
    UniqueRegKey(const UniqueRegKey&) = delete;
    UniqueRegKey& operator=(const UniqueRegKey&) = delete;
    UniqueRegKey(UniqueRegKey&& o) noexcept : k_(std::exchange(o.k_, nullptr)) {}
    UniqueRegKey& operator=(UniqueRegKey&& o) noexcept {
        if (this != &o) {
            reset();
            k_ = std::exchange(o.k_, nullptr);
        }
        return *this;
    }

    HKEY get() const { return k_; }
    HKEY* put() {
        reset();
        return &k_;
    }
    explicit operator bool() const { return k_ != nullptr; }
    void reset() {
        if (k_) RegCloseKey(k_);
        k_ = nullptr;
    }

private:
    HKEY k_ = nullptr;
};

}  // namespace pchc::platform
