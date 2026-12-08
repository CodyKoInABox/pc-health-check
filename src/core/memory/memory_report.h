// Builds the memory components and findings from what the platform layer read. Pure.
//
// Components (ids start with "memory/", shown on the Memory tab):
//   memory/module/<n>   one per populated module (SMBIOS type 17)
//   memory/layout       slots, modules, likely channel population, empty slots
//   memory/commit       commit charge / limit / peak, hardware-reserved memory, page files
//   memory/diagnostics  the newest Windows Memory Diagnostic result (rule memory.diagnostic-errors)
//
// The system overview already writes memory.commit_pct and memory.rated_mhz/configured_mhz on its
// own Memory component, so this report never repeats those keys (the rules would run twice).
// Corrected memory errors (WHEA) belong to the stability collector.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/events/event_record.h"
#include "core/memory/pagefile.h"
#include "core/model.h"
#include "core/result.h"
#include "core/smbios.h"

namespace pchc::memory {

struct PerformanceInfo {  // GetPerformanceInfo, converted to bytes.
    std::uint64_t physicalTotalBytes = 0;
    std::uint64_t commitTotalBytes = 0, commitLimitBytes = 0, commitPeakBytes = 0;
};

struct SmbiosMemory {  // Decoded SMBIOS type 16 and 17 structures.
    std::vector<SmbiosMemoryArray> arrays;
    std::vector<SmbiosMemoryDevice> devices;
};

struct MemoryRaw {
    Result<SmbiosMemory> smbios;
    Result<std::uint64_t> installedKB;  // GetPhysicallyInstalledSystemMemory
    Result<PerformanceInfo> performance;
    Result<std::vector<std::wstring>> pagingFiles;  // Registry PagingFiles (REG_MULTI_SZ)
    Result<std::vector<PageFileUsage>> pageFileUsage;
    Result<std::vector<events::EventRecord>> diagnosticEvents;
};

struct MemoryReport {
    std::vector<Component> components;
    std::vector<Finding> findings;
};

MemoryReport buildMemoryReport(const MemoryRaw& raw);

inline constexpr std::wstring_view kMemoryIdPrefix = L"memory/";

// [heuristic, display only] Hardware-reserved memory worth explaining: integrated graphics
// commonly reserve 128 MB-2 GB; at 1 GiB or more the "missing" RAM is noticeable to users.
inline constexpr std::uint64_t kHardwareReservedInfoBytes = 1024ull * 1024 * 1024;

}  // namespace pchc::memory
