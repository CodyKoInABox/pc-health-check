// Gathers the raw data the system overview needs. Thin I/O only: everything is read-only,
// needs no administrator rights, and each piece is a Result so one failure never hides the rest.
// What the data means is decided by the portable code in core/overview.
#pragma once

#include <windows.h>

#include <cstdint>

#include "core/overview/system_overview.h"
#include "core/result.h"

namespace pchc::platform {

std::int64_t nowUnixMs();
// Milliseconds since Windows started (GetTickCount64; includes time asleep).
std::int64_t uptimeMs();

Result<overview::CpuTopology> cpuTopology();        // GetLogicalProcessorInformationEx
Result<overview::MemoryStatus> memoryStatus();      // GlobalMemoryStatusEx
Result<overview::TpmInfo> tpmInfo();                // TPM Base Services; "no TPM" is a valid answer
Result<overview::FirmwareMode> firmwareMode();      // GetFirmwareType

// Everything above plus the registry and SMBIOS reads.
overview::SystemRaw gatherSystemRaw();

}  // namespace pchc::platform
