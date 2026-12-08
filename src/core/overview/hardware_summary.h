// CPU and memory summaries for the overview. Pure: raw numbers in, honest fields out.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "core/overview/machine_identity.h"
#include "core/result.h"
#include "core/smbios.h"

namespace pchc::overview {

struct CpuTopology {
    std::uint32_t packages = 0;           // Physical processor packages (sockets).
    std::uint32_t physicalCores = 0;
    std::uint32_t logicalProcessors = 0;
    // Hybrid CPUs (Intel 12th gen and later): cores per efficiency class. Equal-class CPUs
    // leave both zero. Higher class = more performant.
    std::uint32_t performanceCores = 0, efficientCores = 0;
};

struct CpuRaw {
    Result<std::wstring> brand;       // Registry ProcessorNameString
    Result<std::wstring> vendor;      // Registry VendorIdentifier
    Result<std::wstring> identifier;  // Registry Identifier, "Intel64 Family 6 Model 158 Stepping 10"
    Result<std::int64_t> nominalMHz;  // Registry ~MHz
    Result<CpuTopology> topology;     // GetLogicalProcessorInformationEx
    Result<SmbiosTable> smbios;       // Fallback for names and counts, and the maximum speed
};

struct CpuSummary {
    SourcedText name, vendor, identifier;
    Result<std::int64_t> nominalMHz;    // The rated clock Windows records, not a live measurement.
    Result<std::int64_t> maxMHz;        // SMBIOS "max speed" of the first populated socket.
    Result<std::int64_t> sockets, cores, threads;
    std::wstring countsSource;
    std::optional<std::wstring> hybridLayout;  // "8 performance + 8 efficient cores"; only for hybrid CPUs.
};

CpuSummary summarizeCpu(const CpuRaw& raw);

struct MemoryStatus {
    std::uint64_t totalPhysicalBytes = 0;  // What Windows can use (installed minus hardware-reserved).
    std::uint64_t availablePhysicalBytes = 0;
    std::uint32_t loadPercent = 0;
    // Commit limit (RAM + page files) and how much of it is still free, from GlobalMemoryStatusEx.
    std::uint64_t commitLimitBytes = 0;
    std::uint64_t commitAvailableBytes = 0;
};

struct MemoryRaw {
    Result<MemoryStatus> status;
    Result<SmbiosTable> smbios;
};

struct MemorySummary {
    Result<double> usableGiB;     // From Windows; slightly below installed when hardware reserves some.
    Result<double> availableGiB;
    Result<std::int64_t> loadPercent;
    Result<double> installedGiB;  // Sum of populated module sizes from SMBIOS.
    Result<std::int64_t> slotsTotal, slotsPopulated;
    Result<std::wstring> type;    // "DDR4"
    Result<std::wstring> speed;   // "3200 MT/s"
    Result<bool> ecc;
    // Facts for the rules engine (memory.commit_pct, memory.rated_mhz, memory.configured_mhz).
    Result<double> commitPercent;          // Commit charge as a share of the commit limit, one decimal.
    Result<std::int64_t> ratedMTs;         // Slowest rated speed among the populated modules.
    Result<std::int64_t> configuredMTs;    // Slowest speed the modules actually run at.
};

MemorySummary summarizeMemory(const MemoryRaw& raw);

}  // namespace pchc::overview
