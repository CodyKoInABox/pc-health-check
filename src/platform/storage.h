// Read-only storage queries: physical disks (descriptors, NVMe identify + health log) and
// mounted volumes. Everything goes through IOCTL_STORAGE_QUERY_PROPERTY and other
// FILE_ANY_ACCESS / query-only calls; no handle is ever opened with write access.
// Parsing and fact building live in core/storage (pure, unit-tested).
#pragma once

#include <windows.h>

#include <cstdint>
#include <vector>

#include "core/storage/storage_facts.h"

namespace pchc::platform {

// Numbers N for which \\.\PhysicalDriveN exists (probes 0..63).
std::vector<std::uint32_t> listPhysicalDisks();

// Reads everything available about one disk. `elevated` only shapes the reason text when a
// query is refused ("requires administrator rights" vs. the system message).
storage::DiskSnapshot readDisk(std::uint32_t number, bool elevated);

// Fixed (non-removable, non-network) volumes that have at least one mount point.
std::vector<storage::VolumeSnapshot> readVolumes();

}  // namespace pchc::platform
