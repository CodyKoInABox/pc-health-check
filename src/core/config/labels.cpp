#include "core/config/labels.h"

namespace pchc::config {
namespace {

struct Label {
    std::wstring_view key, text;
};

constexpr Label kLabels[] = {
    {L"config.startup_enabled", L"Programs that start with Windows"},
    {L"config.startup_disabled", L"Disabled startup entries"},
    {L"config.startup_run_keys", L"From Run / RunOnce keys"},
    {L"config.startup_folder_items", L"From Startup folders"},
    {L"config.startup_logon_tasks", L"Logon tasks (not Windows')"},
    {L"config.startup_complete", L"Every source readable"},
    {L"config.startup_unreadable", L"Could not read"},
    {L"config.startup_item", L"Startup entry"},
    {L"config.visual_effects", L"Visual effects"},
    {L"config.game_mode", L"Game Mode"},
    {L"config.gpu_scheduling", L"Hardware-accelerated GPU scheduling"},
    {L"display.device", L"Display device"},
    {L"display.adapter", L"Graphics adapter"},
    {L"display.primary", L"Main display"},
    {L"display.resolution", L"Resolution"},
    {L"display.refresh_hz", L"Refresh rate"},
    {L"display.max_refresh_hz", L"Highest refresh rate (this resolution)"},
    {L"display.highest_refresh_any_hz", L"Highest refresh rate (any resolution)"},
    {L"display.scale_pct", L"Scaling"},
    {L"pcie.controller", L"Controller"},
    {L"pcie.link_width", L"PCIe link width (current)"},
    {L"pcie.max_link_width", L"PCIe link width (maximum)"},
    {L"pcie.link_gen", L"PCIe generation (current)"},
    {L"pcie.max_link_gen", L"PCIe generation (maximum)"},
};

}  // namespace

std::wstring propertyLabel(std::wstring_view key) {
    for (const Label& l : kLabels)
        if (l.key == key) return std::wstring(l.text);
    return std::wstring(key);
}

}  // namespace pchc::config
