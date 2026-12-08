// Display modes as Windows reports them (EnumDisplaySettingsEx): the current mode, the modes
// the monitor accepts, and the scaling. Pure helpers.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pchc::config {

struct DisplayMode {
    std::uint32_t width = 0, height = 0, hz = 0;
    bool interlaced = false;
};

struct DisplayReading {
    std::wstring device;   // "\\.\DISPLAY1"
    std::wstring monitor;  // Monitor description ("Generic PnP Monitor", "DELL S2721DGF")
    std::wstring adapter;  // Graphics adapter driving it.
    bool primary = false;
    DisplayMode current;
    std::vector<DisplayMode> modes;  // Modes the driver offers for this monitor.
    std::optional<std::uint32_t> dpi;  // Effective DPI of the monitor (96 = 100 %).
};

// Highest progressive refresh rate offered at exactly this resolution; nullopt when no mode
// matches (the list was empty or did not include the current resolution).
std::optional<std::uint32_t> maxRefreshAt(const std::vector<DisplayMode>& modes, std::uint32_t width, std::uint32_t height);

// 96 -> 100, 144 -> 150, 120 -> 125.
std::uint32_t scalePercent(std::uint32_t dpi);

}  // namespace pchc::config
