// Expected sequential read speed class of a disk (from the storage collector's bus type and
// media type facts) and statistics for the opt-in read-speed test.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "core/result.h"

namespace pchc::active {

enum class DiskClass : std::uint8_t { Unknown, Hdd, SataSsd, Nvme };

// Bus "NVMe" -> Nvme; SATA/ATA/SAS/SCSI with media "SSD" -> SataSsd, with "HDD" -> Hdd;
// anything else (USB, SD, RAID, Storage Spaces, virtual disks, unknown media) -> Unknown,
// because no single speed range describes it.
DiskClass classifyDisk(std::wstring_view busType, std::wstring_view mediaType) noexcept;
std::wstring_view diskClassName(DiskClass c) noexcept;

struct ClassBallpark {
    double typicalLowMBps = 0;
    double typicalHighMBps = 0;
    double floorMBps = 0;  // Below this the result is "far below its class" (heuristic).
};
std::optional<ClassBallpark> ballpark(DiskClass c) noexcept;

// MB/s (decimal megabytes, like drive data sheets).
Result<double> throughputMBps(std::uint64_t bytes, double seconds);

struct LatencyStats {
    std::size_t count = 0;
    double iops = 0;      // Reads per second over the whole run.
    double mbps = 0;      // At 4 KiB per read.
    double medianMs = 0;
    double p99Ms = 0;
    double maxMs = 0;
};

// `latenciesUs` per read (any order), `seconds` wall time of the run.
Result<LatencyStats> summarizeRandomReads(std::span<const double> latenciesUs, double seconds, std::uint32_t blockBytes);

}  // namespace pchc::active
