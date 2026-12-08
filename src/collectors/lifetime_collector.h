// Uptime and lifetime: awake time since start, the power-on history in the System event log,
// display adapter / monitor install dates and EDID manufacture dates, and an explicitly labeled
// GPU on-time estimate. Read-only; see docs/LIFETIME.md.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createLifetimeCollector();

}  // namespace pchc
