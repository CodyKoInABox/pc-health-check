// Read-only battery and power-management readers: the battery class driver's query IOCTLs (through
// SetupAPI's battery device interface), the active power plan's processor limits, Fast Startup and
// the system's sleep capabilities. Nothing here changes a power setting.
#pragma once

#include <vector>

#include "core/power/battery_info.h"
#include "core/result.h"

namespace pchc::platform {

// Every battery Windows exposes (a laptop usually has one). An empty list means no battery, which is
// normal for a desktop; an error means the list itself could not be read.
Result<std::vector<power::BatteryReading>> readBatteries();

// Processor min/max state on mains and battery power for the active plan, Fast Startup and sleep
// states. Each part that fails is reported on its own.
power::PowerSettingsSnapshot readPowerSettings();

}  // namespace pchc::platform
