// Read-only storage queries: physical disks (descriptors, NVMe identify + health log, ATA
// SMART for SATA drives and SAT-capable USB bridges) and mounted volumes. Descriptors, NVMe
// and volumes go through IOCTL_STORAGE_QUERY_PROPERTY and other query-only calls. ATA SMART
// needs a read/write handle because Windows defines its IOCTLs that way; only the four
// read-only commands from core/storage/ata.h can be sent through it.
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
