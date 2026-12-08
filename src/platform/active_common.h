// Small helpers shared by the active-test runners (internal to src/platform/active_*.cpp).
#pragma once

#include <windows.h>

#include <algorithm>
#include <string>

#include "platform/active_tests.h"

namespace pchc::platform::active_detail {

class Stopwatch {
public:
    Stopwatch() {
        QueryPerformanceFrequency(&freq_);
        QueryPerformanceCounter(&start_);
    }
    double seconds() const {
        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        return static_cast<double>(now.QuadPart - start_.QuadPart) / static_cast<double>(freq_.QuadPart);
    }

private:
    LARGE_INTEGER freq_{}, start_{};
};

inline bool isCancelled(const TestHooks& h) { return h.cancelled && h.cancelled(); }
inline void say(const TestHooks& h, const std::wstring& line) {
    if (h.log) h.log(line);
}
inline void report(const TestHooks& h, double fraction, const std::wstring& status) {
    if (h.progress) h.progress(std::clamp(fraction, 0.0, 1.0), status);
}

// Sleeps up to `ms` in 50 ms slices; false as soon as the user cancels.
inline bool napOrCancel(unsigned ms, const TestHooks& h) {
    for (unsigned waited = 0; waited < ms; waited += 50) {
        if (isCancelled(h)) return false;
        Sleep(std::min(50u, ms - waited));
    }
    return !isCancelled(h);
}

inline std::wstring mb(std::uint64_t bytes) { return std::to_wstring(bytes / (1024 * 1024)) + L" MB"; }

}  // namespace pchc::platform::active_detail
