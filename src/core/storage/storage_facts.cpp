#include "core/storage/storage_facts.h"

#include <cmath>

#include "core/storage/identity.h"
#include "core/text.h"

namespace pchc::storage {
namespace {

constexpr const wchar_t* kSrcDescriptor = L"IOCTL_STORAGE_QUERY_PROPERTY (StorageDeviceProperty)";
constexpr const wchar_t* kSrcSeekPenalty = L"IOCTL_STORAGE_QUERY_PROPERTY (StorageDeviceSeekPenaltyProperty)";
constexpr const wchar_t* kSrcTrim = L"IOCTL_STORAGE_QUERY_PROPERTY (StorageDeviceTrimProperty)";
constexpr const wchar_t* kSrcCapacity = L"IOCTL_DISK_GET_DRIVE_GEOMETRY_EX";
constexpr const wchar_t* kSrcIdentify = L"NVMe Identify Controller (CNS 01h)";
constexpr const wchar_t* kSrcHealth = L"NVMe SMART/Health log (LID 02h)";
constexpr const wchar_t* kSrcVolume = L"GetVolumeInformationW";
constexpr const wchar_t* kSrcSpace = L"GetDiskFreeSpaceExW";
constexpr const wchar_t* kSrcExtents = L"IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS";

// Rounds for display units (GB with 2 decimals, percent with 1). The exact value is always
// reported next to it in bytes or raw units, so nothing is lost.
double round(double v, int decimals) {
    const double f = std::pow(10.0, decimals);
    return std::round(v * f) / f;
}

Value integer(std::uint64_t v) {
    if (v > 0x7FFF'FFFF'FFFF'FFFFull) return Value{static_cast<double>(v)};
    return Value{static_cast<std::int64_t>(v)};
}

// 128-bit NVMe counters: exact as int when they fit, otherwise an approximate float.
Value counter(const U128& v) {
    if (v.fitsInt64()) return Value{static_cast<std::int64_t>(v.low)};
    return Value{v.approx()};
}

void add(Component& c, const wchar_t* key, Value v, const wchar_t* unit, const wchar_t* source) {
    c.properties.push_back(Property{key, std::move(v), unit, source});
}

template <class T>
Value unavailable(const Result<T>& r) {
    return Value{Unavailable{r.error()}};
}

std::wstring firstNonEmpty(std::initializer_list<const std::optional<std::wstring>*> options) {
    for (const auto* o : options)
        if (o && o->has_value() && !(*o)->empty()) return **o;
    return {};
}

void addTemperature(Component& c, const wchar_t* key, std::uint16_t kelvin, const wchar_t* source,
                    const wchar_t* notReported) {
    if (const auto celsius = kelvinToCelsius(kelvin))
        add(c, key, Value{std::int64_t{*celsius}}, L"\u00b0C", source);
    else
        add(c, key, Value{Unavailable{notReported}}, L"\u00b0C", source);
}

void addNvmeHealth(Component& c, const Result<NvmeHealthLog>& health) {
    if (!health) {
        // The keys the rules judge on are marked unavailable with the reason, so the report says
        // "could not verify" instead of silently omitting the drive's health.
        for (const wchar_t* k : {key::kNvmeCriticalWarning, key::kDiskTemperatureC, key::kNvmeAvailableSparePct,
                                 key::kNvmeSpareThresholdPct, key::kNvmePercentageUsed, key::kNvmeMediaErrors})
            add(c, k, unavailable(health), L"", kSrcHealth);
        return;
    }
    const NvmeHealthLog& h = *health;
    add(c, key::kNvmeCriticalWarning, Value{std::int64_t{h.criticalWarning}}, L"", kSrcHealth);
    addTemperature(c, key::kDiskTemperatureC, h.compositeTemperatureK, L"NVMe SMART/Health log (LID 02h), composite",
                   L"The drive reported no composite temperature (0 K)");
    for (std::size_t i = 0; i < h.sensorK.size(); ++i) {
        if (h.sensorK[i] == 0) continue;  // Sensor not implemented: omit rather than list eight blanks.
        const std::wstring k = L"nvme.sensor" + std::to_wstring(i + 1) + L"_temperature_c";
        c.properties.push_back(
            Property{k, Value{std::int64_t{*kelvinToCelsius(h.sensorK[i])}}, L"\u00b0C", kSrcHealth});
    }
    add(c, key::kNvmeAvailableSparePct, Value{std::int64_t{h.availableSparePct}}, L"%", kSrcHealth);
    add(c, key::kNvmeSpareThresholdPct, Value{std::int64_t{h.availableSpareThresholdPct}}, L"%", kSrcHealth);
    add(c, key::kNvmePercentageUsed, Value{std::int64_t{h.percentageUsed}}, L"%", kSrcHealth);
    add(c, key::kNvmeMediaErrors, counter(h.mediaErrors), L"", kSrcHealth);
    add(c, key::kNvmeErrorLogEntries, counter(h.errorLogEntries), L"", kSrcHealth);
    add(c, key::kNvmePowerOnHours, counter(h.powerOnHours), L"h", kSrcHealth);
    add(c, key::kNvmePowerCycles, counter(h.powerCycles), L"", kSrcHealth);
    add(c, key::kNvmeUnsafeShutdowns, counter(h.unsafeShutdowns), L"", kSrcHealth);
    add(c, key::kNvmeDataReadGb, Value{round(h.dataUnitsRead.approx() * kNvmeDataUnitBytes / 1e9, 2)}, L"GB",
        kSrcHealth);
    add(c, key::kNvmeDataWrittenGb, Value{round(h.dataUnitsWritten.approx() * kNvmeDataUnitBytes / 1e9, 2)}, L"GB",
        kSrcHealth);
    add(c, key::kNvmeDataUnitsRead, counter(h.dataUnitsRead), L"x 512,000 bytes", kSrcHealth);
    add(c, key::kNvmeDataUnitsWritten, counter(h.dataUnitsWritten), L"x 512,000 bytes", kSrcHealth);
    add(c, key::kNvmeWarningTempMinutes, Value{std::int64_t{h.warningTempMinutes}}, L"min", kSrcHealth);
    add(c, key::kNvmeCriticalTempMinutes, Value{std::int64_t{h.criticalTempMinutes}}, L"min", kSrcHealth);
}

}  // namespace

Component diskComponent(const DiskSnapshot& d) {
    const DeviceDescriptor* desc = d.descriptor ? &*d.descriptor : nullptr;
    const NvmeIdentifyController* id =
        d.nvmeIdentify && d.nvmeIdentify->ok() ? &d.nvmeIdentify->value() : nullptr;

    // Prefer what the NVMe controller reports about itself; fall back to the descriptor.
    std::wstring model = id ? id->modelNumber : std::wstring{};
    if (model.empty() && desc) {
        model = firstNonEmpty({&desc->productId});
        if (desc->vendorId && !desc->vendorId->empty() && !model.empty() && !equalsNoCase(*desc->vendorId, L"ATA") &&
            !equalsNoCase(*desc->vendorId, L"NVMe"))
            model = *desc->vendorId + L" " + model;
    }
    std::wstring serial = id ? id->serialNumber : std::wstring{};
    if (serial.empty() && desc && desc->serialNumber) serial = *desc->serialNumber;
    std::wstring firmware = id ? id->firmwareRevision : std::wstring{};
    if (firmware.empty() && desc && desc->productRevision) firmware = *desc->productRevision;
    const wchar_t* idSource = id && !id->modelNumber.empty() ? kSrcIdentify : kSrcDescriptor;

    Component c;
    c.category = Category::Storage;
    c.id = stableDiskId(model, serial, d.number);
    c.name = L"Disk " + std::to_wstring(d.number) + (model.empty() ? L"" : L": " + model);

    add(c, key::kDiskNumber, Value{std::int64_t{d.number}}, L"", L"\\\\.\\PhysicalDrive<N>");
    if (!desc && !id) {
        add(c, key::kDiskModel, unavailable(d.descriptor), L"", kSrcDescriptor);
    } else {
        add(c, key::kDiskModel, model.empty() ? Value{Unavailable{L"The drive reported no model name"}} : Value{model},
            L"", idSource);
        add(c, key::kDiskFirmware,
            firmware.empty() ? Value{Unavailable{L"The drive reported no firmware revision"}} : Value{firmware}, L"",
            idSource);
        add(c, key::kDiskSerial,
            serial.empty() ? Value{Unavailable{L"The drive reported no serial number"}} : Value{maskSerial(serial)},
            L"", L"Masked to the last 4 characters for privacy");
    }

    const bool nvme = (desc && desc->busType == static_cast<std::uint32_t>(BusType::Nvme)) || d.nvmeHealth.has_value();
    if (desc) {
        add(c, key::kDiskBusType, Value{busTypeName(desc->busType)}, L"", kSrcDescriptor);
        add(c, key::kDiskRemovable, Value{desc->removableMedia}, L"", kSrcDescriptor);
    } else {
        add(c, key::kDiskBusType, unavailable(d.descriptor), L"", kSrcDescriptor);
    }

    // Media type: the bus says NVMe; otherwise "incurs seek penalty" separates HDD from SSD.
    if (nvme)
        add(c, key::kDiskMediaType, Value{std::wstring(L"NVMe")}, L"", kSrcDescriptor);
    else if (d.seekPenalty)
        add(c, key::kDiskMediaType, Value{std::wstring(*d.seekPenalty ? L"HDD" : L"SSD")}, L"", kSrcSeekPenalty);
    else
        add(c, key::kDiskMediaType, unavailable(d.seekPenalty), L"", kSrcSeekPenalty);

    if (d.sizeBytes) {
        add(c, key::kDiskSizeBytes, integer(*d.sizeBytes), L"bytes", kSrcCapacity);
        add(c, key::kDiskCapacityGb, Value{round(static_cast<double>(*d.sizeBytes) / 1e9, 1)}, L"GB", kSrcCapacity);
    } else {
        add(c, key::kDiskSizeBytes, unavailable(d.sizeBytes), L"bytes", kSrcCapacity);
    }
    add(c, key::kDiskTrimSupported, d.trimSupported ? Value{*d.trimSupported} : unavailable(d.trimSupported), L"",
        kSrcTrim);

    if (nvme) {
        if (d.nvmeIdentify && d.nvmeIdentify->ok()) {
            addTemperature(c, key::kNvmeWarningTempC, id->warningTempK, kSrcIdentify,
                           L"The drive does not report a warning temperature (WCTEMP = 0)");
            addTemperature(c, key::kNvmeCriticalTempC, id->criticalTempK, kSrcIdentify,
                           L"The drive does not report a critical temperature (CCTEMP = 0)");
        }
        addNvmeHealth(c, d.nvmeHealth ? *d.nvmeHealth : Result<NvmeHealthLog>::fail(L"Not queried"));
    } else {
        std::wstring kind = desc ? busTypeName(desc->busType) : std::wstring(L"this");
        if (desc) {
            const auto bus = static_cast<BusType>(desc->busType);
            if (bus == BusType::Ata || bus == BusType::Sata || bus == BusType::Atapi) kind += L" drives (ATA SMART)";
            else if (bus == BusType::Usb) kind += L" drives (behind a USB bridge)";
            else kind += L" drives";
        } else {
            kind += L" drive";
        }
        add(c, key::kDiskHealthData, Value{Unavailable{L"Health data for " + kind + L" is not read by this version yet"}},
            L"", L"PC Health Check");
    }
    return c;
}

Component volumeComponent(const VolumeSnapshot& v) {
    Component c;
    c.category = Category::Storage;
    const std::wstring where = v.mountPoints.empty() ? v.volumeName : v.mountPoints.front();
    c.id = L"storage/volume/" + where;
    std::wstring display = where;
    if (display.size() == 3 && display[1] == L':' && display[2] == L'\\') display.pop_back();  // "C:\" -> "C:"
    c.name = L"Volume " + display + (v.label.empty() ? L"" : L" (" + v.label + L")");

    add(c, key::kVolumeMountPoints, v.mountPoints.empty() ? Value{Unavailable{L"Not mounted"}} : Value{join(v.mountPoints, L", ")},
        L"", L"GetVolumePathNamesForVolumeNameW");
    if (!v.label.empty()) add(c, key::kVolumeLabel, Value{v.label}, L"", kSrcVolume);
    add(c, key::kVolumeFileSystem, v.fileSystem ? Value{*v.fileSystem} : unavailable(v.fileSystem), L"", kSrcVolume);

    if (v.totalBytes) {
        add(c, key::kVolumeSizeBytes, integer(*v.totalBytes), L"bytes", kSrcSpace);
        add(c, key::kVolumeCapacityGb, Value{round(static_cast<double>(*v.totalBytes) / 1e9, 1)}, L"GB", kSrcSpace);
    } else {
        add(c, key::kVolumeSizeBytes, unavailable(v.totalBytes), L"bytes", kSrcSpace);
    }
    if (v.freeBytes) {
        add(c, key::kVolumeFreeBytes, integer(*v.freeBytes), L"bytes", kSrcSpace);
        add(c, key::kVolumeFreeGb, Value{round(static_cast<double>(*v.freeBytes) / 1e9, 2)}, L"GB", kSrcSpace);
    } else {
        add(c, key::kVolumeFreeBytes, unavailable(v.freeBytes), L"bytes", kSrcSpace);
    }
    if (v.totalBytes && v.freeBytes && *v.totalBytes > 0)
        add(c, key::kVolumeFreePct,
            Value{round(100.0 * static_cast<double>(*v.freeBytes) / static_cast<double>(*v.totalBytes), 1)}, L"%",
            kSrcSpace);
    else
        add(c, key::kVolumeFreePct,
            Value{Unavailable{!v.totalBytes ? v.totalBytes.error() : !v.freeBytes ? v.freeBytes.error()
                                                                                  : L"The volume reports a size of 0"}},
            L"%", kSrcSpace);

    if (v.diskNumbers) {
        std::vector<std::wstring> parts;
        for (std::uint32_t n : *v.diskNumbers) parts.push_back(L"Disk " + std::to_wstring(n));
        add(c, key::kVolumeDisks, parts.empty() ? Value{Unavailable{L"No disk extents reported"}} : Value{join(parts, L", ")},
            L"", kSrcExtents);
    } else {
        add(c, key::kVolumeDisks, unavailable(v.diskNumbers), L"", kSrcExtents);
    }
    return c;
}

StorageRunSummary summarizeStorageRun(const std::vector<DiskSnapshot>& disks, std::size_t volumeCount) {
    StorageRunSummary s;
    std::wstring detail = std::to_wstring(disks.size()) + (disks.size() == 1 ? L" disk, " : L" disks, ") +
                          std::to_wstring(volumeCount) + (volumeCount == 1 ? L" volume." : L" volumes.");
    if (disks.empty()) {
        s.outcome = RunOutcome::Partial;
        s.message = L"No physical disk could be opened. " + detail;
        return s;
    }
    // Group failed NVMe health reads by reason so the message stays short.
    std::vector<std::pair<std::wstring, std::size_t>> reasons;
    for (const DiskSnapshot& d : disks) {
        if (!d.descriptor || !d.nvmeHealth || d.nvmeHealth->ok()) continue;
        bool found = false;
        for (auto& [reason, count] : reasons)
            if (reason == d.nvmeHealth->error()) ++count, found = true;
        if (!found) reasons.emplace_back(d.nvmeHealth->error(), 1);
    }
    std::size_t unreadable = 0;
    for (const DiskSnapshot& d : disks) unreadable += d.descriptor ? 0 : 1;
    if (reasons.empty() && unreadable == 0) {
        s.message = detail;
        return s;
    }
    s.outcome = RunOutcome::Partial;
    s.message = detail;
    for (const auto& [reason, count] : reasons)
        s.message += L" NVMe health of " + std::to_wstring(count) + (count == 1 ? L" drive" : L" drives") +
                     L" not read: " + reason + L".";
    if (unreadable != 0)
        s.message += L" " + std::to_wstring(unreadable) + (unreadable == 1 ? L" disk" : L" disks") +
                     L" could not be queried.";
    return s;
}

}  // namespace pchc::storage
