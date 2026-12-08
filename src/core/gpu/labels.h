// Display labels for the GPU tab ("gpu.temperature_slowdown_c" -> "Slowdown temperature").
// Pure; unknown keys come back unchanged.
#pragma once

#include <string_view>

namespace pchc::gpu {

std::wstring_view propertyLabel(std::wstring_view key);

}  // namespace pchc::gpu
