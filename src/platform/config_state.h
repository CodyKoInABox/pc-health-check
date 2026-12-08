// Read-only reads for the configuration collector: startup programs (Run keys, Startup
// folders, Task Scheduler logon tasks), display modes and scaling, Game Mode / GPU scheduling /
// visual-effect settings, and the PCIe links of NVMe controllers. Nothing is changed.
#pragma once

#include <vector>

#include "core/config/config_report.h"
#include "core/result.h"

namespace pchc::platform {

// HKCU / HKLM Run and RunOnce (64- and 32-bit views) and the user / all-users Startup folders,
// with Task Manager's StartupApproved switches applied. One source per place.
std::vector<config::StartupSource> readStartupRegistryAndFolders();

// Tasks outside \Microsoft\ that have a logon trigger, as far as the current user may read
// them. Needs COM initialized on the calling thread.
config::StartupSource readLogonTasks();

// Displays attached to the desktop: current mode, the modes the driver offers, monitor DPI.
Result<std::vector<config::DisplayReading>> readDisplays();

config::GraphicsSettings readGraphicsSettings();

// NVMe controllers (PCI class code 01 08) and their current / maximum PCIe link.
Result<std::vector<config::NvmeLink>> listNvmeLinks();

}  // namespace pchc::platform
