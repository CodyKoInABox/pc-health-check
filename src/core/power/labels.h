// Display labels for the Power tab ("battery.wear_pct" -> "Wear"). Pure; unknown keys come back
// unchanged.
#pragma once

#include <string>
#include <string_view>

#include "core/model.h"

namespace pchc::power {

std::wstring_view propertyLabel(std::wstring_view key);

// True for the components the Power tab lists: batteries, the power settings, and the active power
// plan that the processor collector reads.
bool isPowerComponent(const Component& c);

}  // namespace pchc::power
