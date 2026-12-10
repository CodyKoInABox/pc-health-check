#include "core/storage/storage_facts.h"

#include <cmath>

#include "core/storage/ata_attributes.h"
#include "core/storage/identity.h"
#include "core/text.h"

namespace pchc::storage {
namespace {

constexpr const wchar_t* kSrcDescriptor = L"IOCTL_STORAGE_QUERY_PROPERTY (StorageDeviceProperty)";
constexpr const wchar_t* kSrcSeekPenalty = L"IOCTL_STORAGE_QUERY_PROPERTY (StorageDeviceSeekPenaltyProperty)";
constexpr const wchar_t* kSrcTrim = L"IOCTL_STORAGE_QUERY_PROPERTY (StorageDeviceTrimProperty)";
constexpr const wchar_t* kSrcCapacity = L"IOCTL_DISK_GET_DRIVE_GEOMETRY_EX";
constexpr const wchar_t* kSrcIdentify = L"NVMe Identify Controller (CNS 01h)";
constexpr const wchar_t* kSrcAtaIdentify = L"ATA IDENTIFY DEVICE";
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

std::wstring padded3(std::uint8_t id) {
    std::wstring s = std::to_wstring(id);
    return std::wstring(3 - s.size(), L'0') + s;
}

std::wstring attributeText(const AtaAttributeRow& r) {
    std::wstring s = r.name + L": current " + std::to_wstring(r.current) + L", worst " + std::to_wstring(r.worst) +
                     L", threshold " + (r.threshold ? std::to_wstring(*r.threshold) : std::wstring(L"unknown")) +
                     L", raw " + hex(r.raw, 12);
    if (!r.decoded.empty()) s += L" (" + r.decoded + L")";
    if (r.failingNow) s += L" - AT OR BELOW THRESHOLD";
    return s;
}

const wchar_t* const kAtaJudgedKeys[] = {key::kSmartOverallPassed, key::kAtaReallocatedSectors,
                                         key::kAtaReportedUncorrectable, key::kAtaPendingSectors,
                                         key::kAtaOfflineUncorrectable, key::kAtaCrcErrors,
                                         key::kAtaFailingAttributes};

void addCounter(Component& c, const wchar_t* k, const std::optional<Result<std::uint64_t>>& v, const std::wstring& src) {
    if (!v) return;  // The drive has no such attribute: nothing to judge.
    c.properties.push_back(Property{k, v->ok() ? integer(v->value()) : Value{Unavailable{v->error()}}, L"", src});
}

void addAtaHealth(Component& c, const AtaSnapshot& a, const std::wstring& model) {
    const std::wstring via = a.transport.empty() ? std::wstring{} : L" via " + a.transport;
    const std::wstring srcData = L"ATA SMART READ DATA" + via;
    if (!a.transport.empty()) c.properties.push_back(Property{key::kAtaTransport, Value{a.transport}, L"", L"PC Health Check"});

    // Why SMART could not be read at all, if it could not.
    std::optional<std::wstring> blocked;
    if (a.identify && !a.identify->smartSupported) blocked = L"The drive does not support SMART";
    else if (a.identify && !a.identify->smartEnabled)
        blocked = L"SMART is turned off on this drive (this app never changes drive settings)";
    else if (!a.data) blocked = a.data.error();

    if (blocked) {
        if (a.viaUsbBridge) {
            // The enclosure's chip answers IDENTIFY for the drive but says SMART is not supported: it
            // is the chip that cannot pass SMART (common with NVMe-in-USB enclosures), which says
            // nothing about the drive behind it, so do not write "the drive does not support SMART".
            if (a.identify && !a.identify->smartSupported)
                blocked = L"The USB enclosure reports that SMART is not supported. That is common and says nothing about the "
                          L"drive's health, but the drive's own health cannot be read through it";
            // A bridge that does not pass ATA commands is common and not a problem with the drive,
            // so no judged key is written; the collector words the reason ("USB bridge doesn't
            // pass SMART: ..." or "requires administrator").
            c.properties.push_back(Property{key::kDiskHealthData, Value{Unavailable{*blocked}}, L"", srcData});
            return;
        }
        for (const wchar_t* k : kAtaJudgedKeys)
            c.properties.push_back(Property{k, Value{Unavailable{*blocked}}, L"", srcData});
        return;
    }

    const AtaDecoded d = decodeAtaAttributes(*a.data, a.thresholds ? &*a.thresholds : nullptr, ataVendorFromModel(model));
    const auto attrSrc = [&](std::uint8_t id) { return L"ATA SMART attribute " + std::to_wstring(id) + via; };
    c.properties.push_back(Property{key::kSmartOverallPassed, a.passed ? Value{*a.passed} : Value{Unavailable{a.passed.error()}},
                                    L"", L"ATA SMART RETURN STATUS" + via});
    addCounter(c, key::kAtaReallocatedSectors, d.reallocated, attrSrc(5));
    addCounter(c, key::kAtaReportedUncorrectable, d.reportedUncorrectable, attrSrc(187));
    addCounter(c, key::kAtaPendingSectors, d.pending, attrSrc(197));
    addCounter(c, key::kAtaOfflineUncorrectable, d.offlineUncorrectable, attrSrc(198));
    addCounter(c, key::kAtaCrcErrors, d.crcErrors, attrSrc(199));
    c.properties.push_back(Property{key::kAtaFailingAttributes,
                                    a.thresholds ? Value{join(d.failing, L", ")} : Value{Unavailable{a.thresholds.error()}},
                                    L"", L"ATA SMART READ THRESHOLDS" + via});
    if (d.life)
        c.properties.push_back(Property{key::kAtaSsdLifeRemainingPct, Value{std::int64_t{d.life->remainingPct}}, L"%",
                                        attrSrc(d.life->attributeId) + L" (normalized value)"});
    if (d.temperatureC)
        c.properties.push_back(Property{key::kDiskTemperatureC,
                                        d.temperatureC->ok() ? Value{d.temperatureC->value()}
                                                             : Value{Unavailable{d.temperatureC->error()}},
                                        L"\u00b0C", attrSrc(d.temperatureAttributeId)});
    if (d.powerOnHours)
        c.properties.push_back(Property{key::kAtaPowerOnHours, integer(*d.powerOnHours), L"h", attrSrc(9)});
    if (d.powerCycles)
        c.properties.push_back(Property{key::kAtaPowerCycles, integer(*d.powerCycles), L"", attrSrc(12)});
    if (d.hostWrittenGb)
        c.properties.push_back(Property{key::kAtaHostWrittenGb, Value{*d.hostWrittenGb}, L"GB", attrSrc(241)});
    if (d.hostReadGb) c.properties.push_back(Property{key::kAtaHostReadGb, Value{*d.hostReadGb}, L"GB", attrSrc(242)});
    for (const AtaAttributeRow& r : d.rows)
        c.properties.push_back(Property{L"ata.attr." + padded3(r.id), Value{attributeText(r)}, L"", attrSrc(r.id)});
}

}  // namespace

Component diskComponent(const DiskSnapshot& d) {
    const DeviceDescriptor* desc = d.descriptor ? &*d.descriptor : nullptr;
    const NvmeIdentifyController* id =
        d.nvmeIdentify && d.nvmeIdentify->ok() ? &d.nvmeIdentify->value() : nullptr;
    const AtaIdentify* ataId = d.ata && d.ata->identify ? &*d.ata->identify : nullptr;

    // Prefer what the NVMe controller reports about itself; fall back to the descriptor.
    std::wstring model = id ? id->modelNumber : ataId ? ataId->model : std::wstring{};
    if (model.empty() && desc) {
        model = firstNonEmpty({&desc->productId});
        if (desc->vendorId && !desc->vendorId->empty() && !model.empty() && !equalsNoCase(*desc->vendorId, L"ATA") &&
            !equalsNoCase(*desc->vendorId, L"NVMe"))
            model = *desc->vendorId + L" " + model;
    }
    std::wstring serial = id ? id->serialNumber : ataId ? ataId->serial : std::wstring{};
    if (serial.empty() && desc && desc->serialNumber) serial = *desc->serialNumber;
    std::wstring firmware = id ? id->firmwareRevision : ataId ? ataId->firmware : std::wstring{};
    if (firmware.empty() && desc && desc->productRevision) firmware = *desc->productRevision;
    const wchar_t* idSource = id && !id->modelNumber.empty()        ? kSrcIdentify
                              : ataId && !ataId->model.empty() ? kSrcAtaIdentify
                                                               : kSrcDescriptor;

    Component c;
    c.category = Category::Storage;
    c.id = stableDiskId(model, serial, d.number);
    c.name = L"Disk " + std::to_wstring(d.number) + (model.empty() ? L"" : L": " + model);

    add(c, key::kDiskNumber, Value{std::int64_t{d.number}}, L"", L"\\\\.\\PhysicalDrive<N>");
    if (!desc && !id && !ataId) {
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
    else if (ataId && ataId->rotationRate)
        add(c, key::kDiskMediaType, Value{std::wstring(*ataId->rotationRate == 1 ? L"SSD" : L"HDD")}, L"",
            L"ATA IDENTIFY DEVICE (nominal rotation rate)");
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
    } else if (d.ata) {
        addAtaHealth(c, *d.ata, model);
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
    // Failed health reads, grouped by kind and reason so the message stays short. USB bridges
    // that do not pass SMART are a normal limitation of the enclosure, not a partial run.
    struct Group {
        const wchar_t* what;
        std::wstring reason;
        std::size_t count;
    };
    std::vector<Group> groups;
    const auto note = [&](const wchar_t* what, const std::wstring& reason) {
        for (Group& g : groups)
            if (g.what == what && g.reason == reason) return void(++g.count);
        groups.push_back({what, reason, 1});
    };
    std::size_t unreadable = 0;
    for (const DiskSnapshot& d : disks) {
        if (!d.descriptor) {
            ++unreadable;
            continue;
        }
        if (d.nvmeHealth && !d.nvmeHealth->ok()) note(L"NVMe health", d.nvmeHealth->error());
        if (d.ata && !d.ata->viaUsbBridge && !d.ata->data.ok()) note(L"SMART data", d.ata->data.error());
    }
    s.message = detail;
    if (groups.empty() && unreadable == 0) return s;
    s.outcome = RunOutcome::Partial;
    for (const Group& g : groups)
        s.message += L" " + std::wstring(g.what) + L" of " + std::to_wstring(g.count) +
                     (g.count == 1 ? L" drive" : L" drives") + L" not read: " + g.reason + L".";
    if (unreadable != 0)
        s.message += L" " + std::to_wstring(unreadable) + (unreadable == 1 ? L" disk" : L" disks") +
                     L" could not be queried.";
    return s;
}

}  // namespace pchc::storage
