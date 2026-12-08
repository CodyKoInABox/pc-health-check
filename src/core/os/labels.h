// Display labels for the Windows & Security tab ("security.uac_level" -> "UAC level"). Pure;
// unknown keys come back unchanged.
#pragma once

#include <string>
#include <string_view>

namespace pchc::os {

std::wstring propertyLabel(std::wstring_view key);

}  // namespace pchc::os
