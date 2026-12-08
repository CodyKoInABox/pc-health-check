// Windows side of the memory collector: SMBIOS memory structures, installed vs usable memory,
// commit, page file configuration and usage, and the Windows Memory Diagnostic events.
// Interpretation lives in core/memory (pure, unit-tested).
#pragma once

#include <atomic>

#include "core/memory/memory_report.h"

namespace pchc::platform {

// COM must be initialised on the calling thread (page file usage comes from WMI).
memory::MemoryRaw gatherMemoryRaw(const std::atomic<bool>* cancel);

}  // namespace pchc::platform
