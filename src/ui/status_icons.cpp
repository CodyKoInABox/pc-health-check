#include "ui/status_icons.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace pchc::ui {
namespace {

struct Rgb {
    double r, g, b;
};

struct Palette {
    Rgb top;      // Fill colour at the top edge (slightly lighter).
    Rgb bottom;   // Fill colour at the bottom edge.
    Rgb outline;
};

constexpr Rgb rgb(int r, int g, int b) { return {static_cast<double>(r), static_cast<double>(g), static_cast<double>(b)}; }

Palette paletteFor(Status s) {
    switch (s) {
        case Status::Ok: return {rgb(120, 205, 100), rgb(46, 160, 52), rgb(28, 106, 32)};
        case Status::Info: return {rgb(130, 185, 245), rgb(52, 120, 210), rgb(28, 76, 148)};
        case Status::Unavailable: return {rgb(200, 200, 200), rgb(150, 150, 150), rgb(105, 105, 105)};
        case Status::Possible: return {rgb(255, 224, 96), rgb(240, 176, 16), rgb(160, 112, 0)};
        case Status::Confirmed: return {rgb(250, 120, 100), rgb(212, 44, 36), rgb(140, 20, 16)};
    }
    return {};
}

struct Segment {
    double x0, y0, x1, y1;  // Unit square, 0..1, y down.
};

// Glyph strokes in white, in the unit square of the icon.
struct Glyph {
    const Segment* segments;
    int count;
    double width;  // Stroke width in unit coordinates.
};

constexpr Segment kCheck[] = {{0.27, 0.52, 0.43, 0.68}, {0.43, 0.68, 0.74, 0.32}};
constexpr Segment kInfo[] = {{0.5, 0.45, 0.5, 0.74}, {0.5, 0.27, 0.5, 0.27}};
constexpr Segment kDots[] = {{0.27, 0.5, 0.27, 0.5}, {0.5, 0.5, 0.5, 0.5}, {0.73, 0.5, 0.73, 0.5}};
constexpr Segment kBang[] = {{0.5, 0.24, 0.5, 0.55}, {0.5, 0.74, 0.5, 0.74}};
constexpr Segment kCross[] = {{0.32, 0.32, 0.68, 0.68}, {0.68, 0.32, 0.32, 0.68}};

Glyph glyphFor(Status s) {
    switch (s) {
        case Status::Ok: return {kCheck, 2, 0.15};
        case Status::Info: return {kInfo, 2, 0.15};
        case Status::Unavailable: return {kDots, 3, 0.15};
        case Status::Possible: return {kBang, 2, 0.16};
        case Status::Confirmed: return {kCross, 2, 0.15};
    }
    return {};
}

double distToSegment(double px, double py, const Segment& s) {
    const double dx = s.x1 - s.x0, dy = s.y1 - s.y0;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0 ? ((px - s.x0) * dx + (py - s.y0) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    const double cx = s.x0 + t * dx - px, cy = s.y0 + t * dy - py;
    return std::sqrt(cx * cx + cy * cy);
}

// Renders one icon as straight-alpha BGRA, 4x4 supersampled for smooth edges.
void render(Status status, int size, std::uint32_t* out) {
    const Palette pal = paletteFor(status);
    const Glyph glyph = glyphFor(status);
    constexpr int kSub = 4;
    const double half = size / 2.0;
    const double outer = half - 0.5;
    const double inner = outer - std::max(1.0, size / 16.0);

    for (int y = 0; y < size; ++y) {
        for (int x = 0; x < size; ++x) {
            double sr = 0, sg = 0, sb = 0;
            int covered = 0;
            for (int sy = 0; sy < kSub; ++sy) {
                for (int sx = 0; sx < kSub; ++sx) {
                    const double px = x + (sx + 0.5) / kSub, py = y + (sy + 0.5) / kSub;
                    const double d = std::hypot(px - half, py - half);
                    if (d > outer) continue;
                    ++covered;
                    Rgb c = pal.outline;
                    if (d <= inner) {
                        const double t = std::clamp(py / size, 0.0, 1.0);
                        c = {pal.top.r + (pal.bottom.r - pal.top.r) * t, pal.top.g + (pal.bottom.g - pal.top.g) * t,
                             pal.top.b + (pal.bottom.b - pal.top.b) * t};
                        for (int i = 0; i < glyph.count; ++i) {
                            if (distToSegment(px / size, py / size, glyph.segments[i]) <= glyph.width / 2) {
                                c = rgb(255, 255, 255);
                                break;
                            }
                        }
                    }
                    sr += c.r;
                    sg += c.g;
                    sb += c.b;
                }
            }
            std::uint32_t pixel = 0;
            if (covered) {
                const auto a = static_cast<std::uint32_t>(covered * 255 / (kSub * kSub));
                pixel = (a << 24) | (static_cast<std::uint32_t>(sr / covered + 0.5) << 16) |
                        (static_cast<std::uint32_t>(sg / covered + 0.5) << 8) |
                        static_cast<std::uint32_t>(sb / covered + 0.5);
            }
            out[y * size + x] = pixel;
        }
    }
}

}  // namespace

COLORREF statusColor(Status s) noexcept {
    const Rgb c = paletteFor(s).bottom;
    return RGB(static_cast<int>(c.r), static_cast<int>(c.g), static_cast<int>(c.b));
}

HIMAGELIST createStatusImageList(int dpi) {
    const int size = std::max(12, MulDiv(16, dpi, 96));
    constexpr int kCount = 5;
    HIMAGELIST list = ImageList_Create(size, size, ILC_COLOR32, kCount, 0);
    if (!list) return nullptr;

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(bmi.bmiHeader);
    bmi.bmiHeader.biWidth = size;
    bmi.bmiHeader.biHeight = -size;  // Top-down.
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    for (int i = 0; i < kCount; ++i) {
        void* bits = nullptr;
        HBITMAP bitmap = CreateDIBSection(nullptr, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!bitmap) continue;  // Detected below: the image count would not match.
        render(static_cast<Status>(i), size, static_cast<std::uint32_t*>(bits));
        ImageList_Add(list, bitmap, nullptr);
        DeleteObject(bitmap);
    }
    if (ImageList_GetImageCount(list) != kCount) {  // Indexes would not match Status: do not show icons.
        ImageList_Destroy(list);
        return nullptr;
    }
    return list;
}

}  // namespace pchc::ui
