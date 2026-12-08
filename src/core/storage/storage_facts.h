// Turns what the storage collector read from Windows into report components (facts).
// Pure: the collector fills the snapshots, these functions decide keys, units, sources and
// what is unavailable and why. Unit-tested on Linux.
//
// Keys the rules judge on come from the shared schema in core/rules/facts.h (docs/RULES.md);
// the others are reported for the user and for report comparison only.
// Each health protocol is an optional snapshot member with its own key family: NVMe (nvme.*)
// and ATA SMART for SATA drives and SAT-capable USB bridges (ata.*).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/model.h"
#include "core/result.h"
#include "core/rules/facts.h"
#include "core/storage/ata.h"
#include "core/storage/descriptors.h"
#include "core/storage/nvme.h"

namespace pchc::storage {

namespace key {
inline constexpr const wchar_t* kDiskNumber = L"disk.number";
inline constexpr const wchar_t* kDiskModel = L"disk.model";
inline constexpr const wchar_t* kDiskFirmware = L"disk.firmware";
inline constexpr const wchar_t* kDiskSerial = L"disk.serial_masked";
inline constexpr const wchar_t* kDiskBusType = L"disk.bus_type";
inline constexpr const wchar_t* kDiskMediaType = rules::fact::kDiskMediaType;  // Judged by the rules.
inline constexpr const wchar_t* kDiskSizeBytes = L"disk.size_bytes";
inline constexpr const wchar_t* kDiskCapacityGb = L"disk.capacity_gb";
inline constexpr const wchar_t* kDiskRemovable = L"disk.removable";
inline constexpr const wchar_t* kDiskTrimSupported = L"disk.trim_supported";
inline constexpr const wchar_t* kDiskTemperatureC = rules::fact::kDiskTemperatureC;  // Judged by the rules.
inline constexpr const wchar_t* kDiskHealthData = L"disk.health_data";

inline constexpr const wchar_t* kNvmeCriticalWarning = rules::fact::kNvmeCriticalWarning;  // Judged by the rules.
inline constexpr const wchar_t* kNvmeAvailableSparePct = rules::fact::kNvmeAvailableSparePct;  // Judged by the rules.
inline constexpr const wchar_t* kNvmeSpareThresholdPct = rules::fact::kNvmeSpareThresholdPct;  // Judged by the rules.
inline constexpr const wchar_t* kNvmePercentageUsed = rules::fact::kNvmePercentageUsed;  // Judged by the rules.
inline constexpr const wchar_t* kNvmeMediaErrors = rules::fact::kNvmeMediaErrors;  // Judged by the rules.
inline constexpr const wchar_t* kNvmeErrorLogEntries = L"nvme.error_log_entries";
inline constexpr const wchar_t* kNvmePowerOnHours = L"nvme.power_on_hours";
inline constexpr const wchar_t* kNvmePowerCycles = L"nvme.power_cycles";
inline constexpr const wchar_t* kNvmeUnsafeShutdowns = L"nvme.unsafe_shutdowns";
inline constexpr const wchar_t* kNvmeDataReadGb = L"nvme.data_read_gb";
inline constexpr const wchar_t* kNvmeDataWrittenGb = L"nvme.data_written_gb";
inline constexpr const wchar_t* kNvmeDataUnitsRead = L"nvme.data_units_read";
inline constexpr const wchar_t* kNvmeDataUnitsWritten = L"nvme.data_units_written";
inline constexpr const wchar_t* kNvmeWarningTempMinutes = L"nvme.warning_temp_minutes";
inline constexpr const wchar_t* kNvmeCriticalTempMinutes = L"nvme.critical_temp_minutes";
inline constexpr const wchar_t* kNvmeWarningTempC = rules::fact::kNvmeWarningTempC;  // Judged by the rules.
inline constexpr const wchar_t* kNvmeCriticalTempC = rules::fact::kNvmeCriticalTempC;  // Judged by the rules.
// nvme.sensor<N>_temperature_c for N = 1..8, only for implemented sensors.

inline constexpr const wchar_t* kSmartOverallPassed = rules::fact::kSmartOverallPassed;  // Judged by the rules.
inline constexpr const wchar_t* kAtaReallocatedSectors = rules::fact::kAtaReallocatedSectors;  // Judged by the rules.
inline constexpr const wchar_t* kAtaReportedUncorrectable = rules::fact::kAtaReportedUncorrectable;  // Judged by the rules.
inline constexpr const wchar_t* kAtaPendingSectors = rules::fact::kAtaPendingSectors;  // Judged by the rules.
inline constexpr const wchar_t* kAtaOfflineUncorrectable = rules::fact::kAtaOfflineUncorrectable;  // Judged by the rules.
inline constexpr const wchar_t* kAtaCrcErrors = rules::fact::kAtaCrcErrors;  // Judged by the rules.
inline constexpr const wchar_t* kAtaFailingAttributes = rules::fact::kAtaFailingAttributes;  // Judged by the rules.
inline constexpr const wchar_t* kAtaSsdLifeRemainingPct = rules::fact::kAtaSsdLifeRemainingPct;  // Judged by the rules.
inline constexpr const wchar_t* kAtaTransport = L"ata.transport";
inline constexpr const wchar_t* kAtaPowerOnHours = L"ata.power_on_hours";
inline constexpr const wchar_t* kAtaPowerCycles = L"ata.power_cycles";
inline constexpr const wchar_t* kAtaHostWrittenGb = L"ata.host_written_gb";
inline constexpr const wchar_t* kAtaHostReadGb = L"ata.host_read_gb";
// ata.attr.<NNN> (zero-padded id) for every attribute in the drive's table: name, current,
// worst, threshold, raw value and the decoded value where it is interpreted.

inline constexpr const wchar_t* kVolumeMountPoints = L"volume.mount_points";
inline constexpr const wchar_t* kVolumeLabel = L"volume.label";
inline constexpr const wchar_t* kVolumeFileSystem = L"volume.file_system";
inline constexpr const wchar_t* kVolumeSizeBytes = L"volume.size_bytes";
inline constexpr const wchar_t* kVolumeCapacityGb = L"volume.capacity_gb";
inline constexpr const wchar_t* kVolumeFreeBytes = rules::fact::kVolumeFreeBytes;  // Judged by the rules.
inline constexpr const wchar_t* kVolumeFreeGb = L"volume.free_gb";
inline constexpr const wchar_t* kVolumeFreePct = rules::fact::kVolumeFreePct;  // Judged by the rules.
inline constexpr const wchar_t* kVolumeDisks = L"volume.disks";
}  // namespace key

struct AtaSnapshot {
    std::wstring transport;  // How the commands reached the drive, e.g. "IOCTL_ATA_PASS_THROUGH".
    bool viaUsbBridge = false;
    Result<AtaIdentify> identify = Failure{L"Not queried"};
    Result<AtaSmartData> data = Failure{L"Not queried"};
    Result<std::vector<AtaThreshold>> thresholds = Failure{L"Not queried"};
    Result<bool> passed = Failure{L"Not queried"};  // SMART RETURN STATUS.
};

// Everything the collector learned about one physical disk. Each query is a Result so its
// failure reason reaches the report verbatim.
struct DiskSnapshot {
    std::uint32_t number = 0;  // \\.\PhysicalDriveN
    Result<DeviceDescriptor> descriptor = Failure{L"Not queried"};
    Result<bool> seekPenalty = Failure{L"Not queried"};
    Result<bool> trimSupported = Failure{L"Not queried"};
    Result<std::uint64_t> sizeBytes = Failure{L"Not queried"};
    // NVMe only (nullopt for other buses).
    std::optional<Result<NvmeIdentifyController>> nvmeIdentify;
    std::optional<Result<NvmeHealthLog>> nvmeHealth;
    // ATA SMART (SATA drives, and USB drives whose bridge passes ATA commands); nullopt when
    // not attempted. A transport that cannot be used fails every member with its reason.
    std::optional<AtaSnapshot> ata;
};

Component diskComponent(const DiskSnapshot& disk);

struct VolumeSnapshot {
    std::wstring volumeName;                // \\?\Volume{GUID}\ (not reported; used as fallback id)
    std::vector<std::wstring> mountPoints;  // "C:\", "D:\Data\"
    std::wstring label;
    Result<std::wstring> fileSystem = Failure{L"Not queried"};
    Result<std::uint64_t> totalBytes = Failure{L"Not queried"};
    Result<std::uint64_t> freeBytes = Failure{L"Not queried"};  // Free to the whole volume, not per-user quota.
    Result<std::vector<std::uint32_t>> diskNumbers = Failure{L"Not queried"};
};

Component volumeComponent(const VolumeSnapshot& volume);

// Outcome of the storage collector run: Completed when every disk answered every query
// that applies to it, Partial (with a plain-language message) otherwise.
struct StorageRunSummary {
    RunOutcome outcome = RunOutcome::Completed;
    std::wstring message;
};
StorageRunSummary summarizeStorageRun(const std::vector<DiskSnapshot>& disks, std::size_t volumeCount);

}  // namespace pchc::storage
