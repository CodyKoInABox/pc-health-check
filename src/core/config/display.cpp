#include "core/config/display.h"

#include <algorithm>

namespace pchc::config {

std::optional<std::uint32_t> maxRefreshAt(const std::vector<DisplayMode>& modes, std::uint32_t width, std::uint32_t height) {
    std::optional<std::uint32_t> best;
    for (const DisplayMode& m : modes) {
        if (m.interlaced || m.width != width || m.height != height || m.hz <= 1) continue;  // 0/1 = "hardware default"
        best = std::max(best.value_or(0), m.hz);
    }
    return best;
}

std::uint32_t scalePercent(std::uint32_t dpi) { return (dpi * 100 + 48) / 96; }

}  // namespace pchc::config
