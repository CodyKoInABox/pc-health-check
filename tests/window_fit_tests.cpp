#include "core/window_fit.h"
#include "test_support.h"

using pchc::core::Box;
using pchc::core::fitInto;

TEST_CASE("window fit: leaves a window that fits") {
    const Box area{0, 0, 1920, 1040};
    const Box w{100, 80, 1180, 740};
    CHECK(fitInto(w, area) == w);
}

TEST_CASE("window fit: shrinks an oversized window to the work area") {
    const Box area{0, 0, 1920, 1040};
    const Box w{40, 30, 2200, 1500};  // 1080x660 at 192 DPI is 2160x1320.
    CHECK(fitInto(w, area) == area);
}

TEST_CASE("window fit: moves a window back inside") {
    const Box area{0, 0, 1920, 1040};
    CHECK((fitInto({1500, 900, 2580, 1560}, area) == Box{840, 380, 1920, 1040}));
    CHECK((fitInto({-300, -50, 780, 610}, area) == Box{0, 0, 1080, 660}));
}

TEST_CASE("window fit: handles a work area that does not start at the origin") {
    const Box area{-1920, 0, 0, 1040};  // A monitor to the left of the primary one.
    CHECK((fitInto({-2100, 20, -1000, 700}, area) == Box{-1920, 20, -820, 700}));
}
