// Present "Display" class devices from SetupAPI: description, hardware ID, PCI bus number,
// driver version / date / provider and the PCI Express link width and speed (current and
// maximum) that Windows' PCI driver reports. Read-only device property queries.
#pragma once

#include <vector>

#include "core/gpu/gpu_report.h"
#include "core/result.h"

namespace pchc::platform {

Result<std::vector<gpu::DisplayDevice>> listDisplayDevices();

}  // namespace pchc::platform
