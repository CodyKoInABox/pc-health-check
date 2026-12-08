// Windows reads for the lifetime collector: awake time since the kernel started, the Fast
// Startup setting, and the install dates / EDID of the display adapters and monitors.
// Read-only (SetupAPI queries and registry reads with KEY_READ).
#pragma once

#include <cstdint>
#include <vector>

#include "core/lifetime/lifetime_report.h"
#include "core/result.h"

namespace pchc::platform {

std::int64_t tickUptimeMs();                  // GetTickCount64
Result<std::int64_t> unbiasedAwakeMs();       // QueryUnbiasedInterruptTime, in ms
Result<bool> fastStartupEnabled();            // HiberbootEnabled
Result<std::vector<lifetime::DeviceDates>> displayAdapterDates();
Result<std::vector<lifetime::MonitorReading>> monitorReadings();

}  // namespace pchc::platform
