// Turns what the configuration collector read (startup programs, displays, graphics and
// visual-effect settings, NVMe PCIe links) into report components with the rule facts of
// core/rules/facts.h. Pure.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/config/display.h"
#include "core/config/startup.h"
#include "core/model.h"
#include "core/result.h"

namespace pchc::config {

// Every component this collector builds has an id starting with this ("config/...").
inline constexpr std::wstring_view kConfigIdPrefix = L"config/";

// A registry DWORD that may legitimately be absent: nullopt = not set (Windows' default applies).
using OptionalSetting = Result<std::optional<std::int64_t>>;

struct GraphicsSettings {
    OptionalSetting visualEffects;  // HKCU ...\Explorer\VisualEffects VisualFXSetting
    OptionalSetting gameMode;       // HKCU Software\Microsoft\GameBar AutoGameModeEnabled
    OptionalSetting gpuScheduling;  // HKLM ...\Control\GraphicsDrivers HwSchMode
};

// "Let Windows choose", "Best appearance", "Best performance", "Custom" (VisualFXSetting 0..3).
std::wstring visualEffectsName(const std::optional<std::int64_t>& v);
// AutoGameModeEnabled: 0 = off; 1 or not set = on (the default since Windows 10 1703).
std::wstring gameModeName(const std::optional<std::int64_t>& v);
// HwSchMode: 2 = on, 1 = off, not set = Windows decides per GPU and driver.
std::wstring gpuSchedulingName(const std::optional<std::int64_t>& v);

// An NVMe controller on PCI Express and the drive behind it.
struct NvmeLink {
    std::wstring controller;  // "Standard NVM Express Controller"
    std::wstring drive;       // "Samsung SSD 980 1TB", empty when the disk was not found
    std::optional<Result<std::uint32_t>> width, maxWidth, speed, maxSpeed;  // speed = PCIe generation
};

struct ConfigInputs {
    std::vector<StartupSource> startup;
    Result<std::vector<DisplayReading>> displays;
    GraphicsSettings graphics;
    Result<std::vector<NvmeLink>> nvme;
};

std::vector<Component> buildConfigComponents(const ConfigInputs& in);

}  // namespace pchc::config
