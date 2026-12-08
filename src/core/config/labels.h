// Display labels for the Configuration tab ("config.startup_enabled" -> "Programs that start
// with Windows"). Pure; unknown keys come back unchanged.
#pragma once

#include <string>
#include <string_view>

namespace pchc::config {

std::wstring propertyLabel(std::wstring_view key);

}  // namespace pchc::config
