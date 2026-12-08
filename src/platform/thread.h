// Minimal Win32 thread and lock wrappers.
//
// std::thread / std::mutex work with mingw-w64, but a static libstdc++ drags in
// std::system_error, locales and iostreams with them (~1 MB). These wrappers keep the exe
// small and behave the same under MSVC.
#pragma once

#include <windows.h>

#include <functional>
#include <memory>
#include <utility>

namespace pchc::platform {

class Thread {
public:
    Thread() = default;
    ~Thread() { join(); }
    Thread(const Thread&) = delete;
    Thread& operator=(const Thread&) = delete;

    // Returns false if the thread could not be created (nothing runs in that case).
    bool start(std::function<void()> body) {
        join();
        auto heap = std::make_unique<std::function<void()>>(std::move(body));
        handle_ = CreateThread(nullptr, 0, &Thread::trampoline, heap.get(), 0, nullptr);
        if (!handle_) return false;
        heap.release();  // Owned by the new thread now.
        return true;
    }

    void join() {
        if (!handle_) return;
        WaitForSingleObject(handle_, INFINITE);
        CloseHandle(handle_);
        handle_ = nullptr;
    }

    bool joinable() const { return handle_ != nullptr; }

private:
    static DWORD WINAPI trampoline(void* param) {
        std::unique_ptr<std::function<void()>> body(static_cast<std::function<void()>*>(param));
        (*body)();
        return 0;
    }

    HANDLE handle_ = nullptr;
};

class SrwLock {
public:
    void lock() { AcquireSRWLockExclusive(&lock_); }
    void unlock() { ReleaseSRWLockExclusive(&lock_); }

private:
    SRWLOCK lock_ = SRWLOCK_INIT;
};

class ScopedLock {
public:
    explicit ScopedLock(SrwLock& lock) : lock_(lock) { lock_.lock(); }
    ~ScopedLock() { lock_.unlock(); }
    ScopedLock(const ScopedLock&) = delete;
    ScopedLock& operator=(const ScopedLock&) = delete;

private:
    SrwLock& lock_;
};

}  // namespace pchc::platform
