// NVIDIA Management Library access: nvml.dll is loaded at run time (System32 first, where
// current drivers install it, then the older "NVIDIA Corporation\NVSMI" folder under Program
// Files), its entry points are looked up by name and core/gpu/nvml_reader does the reading.
#pragma once

#include "core/gpu/nvml_reader.h"
#include "core/result.h"

namespace pchc::platform {

// One read of every NVIDIA GPU; failure = nvml.dll could not be loaded (with both reasons).
// NVML's own init errors are inside the snapshot (NvmlSnapshot::error).
Result<gpu::NvmlSnapshot> readNvidiaGpus();

}  // namespace pchc::platform
