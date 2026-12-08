#include "core/window_fit.h"

#include <algorithm>

namespace pchc::core {

Box fitInto(const Box& window, const Box& area) {
    const int w = std::min(window.width(), area.width());
    const int h = std::min(window.height(), area.height());
    const int left = std::clamp(window.left, area.left, area.right - w);
    const int top = std::clamp(window.top, area.top, area.bottom - h);
    return {left, top, left + w, top + h};
}

}  // namespace pchc::core
