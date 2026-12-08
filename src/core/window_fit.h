// Fits a window rectangle into a monitor's work area (portable, so it is unit-tested).
#pragma once

namespace pchc::core {

struct Box {
    int left = 0, top = 0, right = 0, bottom = 0;
    int width() const { return right - left; }
    int height() const { return bottom - top; }
    friend bool operator==(const Box&, const Box&) = default;
};

// Returns `window` shrunk to at most `area`'s size and moved so that it lies inside `area`.
// A window that already fits is returned unchanged. Used for the initial window: at 192 DPI the
// scaled default size (2160 px wide) is larger than a 1920 px monitor.
Box fitInto(const Box& window, const Box& area);

}  // namespace pchc::core
