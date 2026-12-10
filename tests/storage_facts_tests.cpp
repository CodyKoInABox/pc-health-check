#include <string>

#include "core/storage/storage_facts.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::storage;

namespace {

const Property* find(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}
template <class T>
bool is(const Component& c, std::wstring_view key, const T& expected) {
    const Property* p = find(c, key);
    if (!p) return false;
    const T* v = std::get_if<T>(&p->value);
    return v && *v == expected;
}
bool unavailableWith(const Component& c, std::wstring_view key, std::wstring_view reasonPart) {
    const Property* p = find(c, key);
    if (!p) return false;
    const auto* u = std::get_if<Unavailable>(&p->value);
    return u && u->reason.find(reasonPart) != std::wstring::npos;
}

DeviceDescriptor nvmeDescriptor() {
    DeviceDescriptor d;
    d.busType = static_cast<std::uint32_t>(BusType::Nvme);
    d.productId = L"Samsung SSD 980 1TB";
    d.productRevision = L"3B4QFXO7";
    d.serialNumber = L"0025_38B1_1111_2222.";
    return d;
}

NvmeHealthLog healthyLog() {
    NvmeHealthLog h;
    h.compositeTemperatureK = 310;
    h.availableSparePct = 100;
    h.availableSpareThresholdPct = 10;
    h.percentageUsed = 3;
    h.dataUnitsRead = {2'000'000, 0};      // 1,024 GB
    h.dataUnitsWritten = {1'000'000, 0};   // 512 GB
    h.powerOnHours = {1'500, 0};
    h.powerCycles = {800, 0};
    h.unsafeShutdowns = {12, 0};
    h.sensorK[0] = 305;
    h.sensorK[2] = 315;
    return h;
}

DiskSnapshot nvmeDisk() {
    DiskSnapshot d;
    d.number = 0;
    d.descriptor = nvmeDescriptor();
    d.seekPenalty = false;
    d.trimSupported = true;
    d.sizeBytes = std::uint64_t{1'000'204'886'016};
    NvmeIdentifyController id;
    id.modelNumber = L"Samsung SSD 980 1TB";
    id.serialNumber = L"S5GXNF0R123456";
    id.firmwareRevision = L"3B4QFXO7";
    id.warningTempK = 355;
    id.criticalTempK = 0;
    d.nvmeIdentify = Result<NvmeIdentifyController>(id);
    d.nvmeHealth = Result<NvmeHealthLog>(healthyLog());
    return d;
}

}  // namespace

TEST_CASE("disk facts: NVMe drive with identify and health log") {
    const Component c = diskComponent(nvmeDisk());
    CHECK(c.category == Category::Storage);
    CHECK(c.name == L"Disk 0: Samsung SSD 980 1TB");
    CHECK(c.id.rfind(L"storage/disk-", 0) == 0);
    CHECK(is(c, L"disk.model", std::wstring(L"Samsung SSD 980 1TB")));
    CHECK(is(c, L"disk.serial_masked", std::wstring(L"**********3456")));
    CHECK(is(c, L"disk.media_type", std::wstring(L"NVMe")));
    CHECK(is(c, L"disk.bus_type", std::wstring(L"NVMe")));
    CHECK(is(c, L"disk.size_bytes", std::int64_t{1'000'204'886'016}));
    CHECK(is(c, L"disk.capacity_gb", 1000.2));
    CHECK(is(c, L"disk.trim_supported", true));
    CHECK(is(c, L"disk.temperature_c", std::int64_t{37}));
    CHECK(is(c, L"nvme.sensor1_temperature_c", std::int64_t{32}));
    CHECK(!find(c, L"nvme.sensor2_temperature_c"));  // Not implemented: omitted.
    CHECK(is(c, L"nvme.sensor3_temperature_c", std::int64_t{42}));
    CHECK(is(c, L"nvme.percentage_used", std::int64_t{3}));
    CHECK(is(c, L"nvme.available_spare_pct", std::int64_t{100}));
    CHECK(is(c, L"nvme.available_spare_threshold_pct", std::int64_t{10}));
    CHECK(is(c, L"nvme.critical_warning", std::int64_t{0}));
    CHECK(is(c, L"nvme.power_on_hours", std::int64_t{1'500}));
    CHECK(is(c, L"nvme.unsafe_shutdowns", std::int64_t{12}));
    CHECK(is(c, L"nvme.data_read_gb", 1024.0));
    CHECK(is(c, L"nvme.data_written_gb", 512.0));
    CHECK(is(c, L"nvme.data_units_written", std::int64_t{1'000'000}));
    CHECK(is(c, L"nvme.warning_temp_c", std::int64_t{82}));
    CHECK(unavailableWith(c, L"nvme.critical_temp_c", L"CCTEMP = 0"));
    CHECK(!find(c, L"disk.health_data"));
    // The full serial never appears anywhere in the component.
    for (const Property& p : c.properties) CHECK(formatValue(p.value).find(L"S5GXNF0R") == std::wstring::npos);
    CHECK(c.id.find(L"S5GX") == std::wstring::npos);
}

TEST_CASE("disk facts: health log not readable -> judged keys unavailable with the reason") {
    DiskSnapshot d = nvmeDisk();
    d.nvmeHealth = Result<NvmeHealthLog>::fail(L"Requires administrator rights");
    const Component c = diskComponent(d);
    for (const wchar_t* k : {L"nvme.critical_warning", L"disk.temperature_c", L"nvme.percentage_used",
                             L"nvme.available_spare_pct", L"nvme.available_spare_threshold_pct", L"nvme.media_errors"})
        CHECK(unavailableWith(c, k, L"Requires administrator rights"));
    CHECK(!find(c, L"nvme.power_on_hours"));
    CHECK(is(c, L"disk.model", std::wstring(L"Samsung SSD 980 1TB")));
}

TEST_CASE("disk facts: zero composite temperature is not reported as 0 or -273") {
    DiskSnapshot d = nvmeDisk();
    NvmeHealthLog h = healthyLog();
    h.compositeTemperatureK = 0;
    d.nvmeHealth = Result<NvmeHealthLog>(h);
    CHECK(unavailableWith(diskComponent(d), L"disk.temperature_c", L"0 K"));
}

TEST_CASE("disk facts: SATA SSD and HDD use the seek penalty; health is marked not read yet") {
    DiskSnapshot d;
    d.number = 1;
    DeviceDescriptor desc;
    desc.busType = static_cast<std::uint32_t>(BusType::Sata);
    desc.vendorId = L"ATA";
    desc.productId = L"WDC WD40EFRX-68N32N0";
    desc.serialNumber = L"WD-WCC7K1234567";
    d.descriptor = desc;
    d.seekPenalty = true;
    d.trimSupported = false;
    d.sizeBytes = Result<std::uint64_t>::fail(L"Access is denied. (0x5)");
    Component c = diskComponent(d);
    CHECK(c.name == L"Disk 1: WDC WD40EFRX-68N32N0");  // Vendor "ATA" is not part of the model.
    CHECK(is(c, L"disk.media_type", std::wstring(L"HDD")));
    CHECK(is(c, L"disk.bus_type", std::wstring(L"SATA")));
    CHECK(unavailableWith(c, L"disk.size_bytes", L"Access is denied"));
    CHECK(!find(c, L"disk.capacity_gb"));
    CHECK(unavailableWith(c, L"disk.health_data", L"SATA drives (ATA SMART) is not read by this version"));
    CHECK(!find(c, L"nvme.percentage_used"));
    d.seekPenalty = false;
    CHECK(is(diskComponent(d), L"disk.media_type", std::wstring(L"SSD")));
    d.seekPenalty = Result<bool>::fail(L"Not supported");
    CHECK(unavailableWith(diskComponent(d), L"disk.media_type", L"Not supported"));
    desc.busType = static_cast<std::uint32_t>(BusType::Scsi);  // Virtual disks are usually SCSI.
    d.descriptor = desc;
    CHECK(unavailableWith(diskComponent(d), L"disk.health_data", L"for SCSI drives is not read by this version"));
    desc.busType = static_cast<std::uint32_t>(BusType::Usb);
    d.descriptor = desc;
    CHECK(unavailableWith(diskComponent(d), L"disk.health_data", L"USB drives (behind a USB bridge)"));

    desc.vendorId = L"Kingston";
    desc.productId = L"DataTraveler";
    d.descriptor = desc;
    CHECK(diskComponent(d).name == L"Disk 1: Kingston DataTraveler");
}

TEST_CASE("disk facts: no descriptor at all") {
    DiskSnapshot d;
    d.number = 4;
    d.descriptor = Result<DeviceDescriptor>::fail(L"The device is not ready. (0x15)");
    const Component c = diskComponent(d);
    CHECK(c.name == L"Disk 4" && c.id == L"storage/disk4");
    CHECK(unavailableWith(c, L"disk.model", L"not ready"));
    CHECK(unavailableWith(c, L"disk.bus_type", L"not ready"));
}

TEST_CASE("disk facts: huge 128-bit counters do not wrap") {
    DiskSnapshot d = nvmeDisk();
    NvmeHealthLog h = healthyLog();
    h.powerOnHours = {5, 1};
    d.nvmeHealth = Result<NvmeHealthLog>(h);
    const Component c = diskComponent(d);
    const Property* p = find(c, L"nvme.power_on_hours");
    CHECK(p && std::holds_alternative<double>(p->value) && std::get<double>(p->value) > 1.8e19);
}

TEST_CASE("volume facts: free space, percent and disks") {
    VolumeSnapshot v;
    v.volumeName = L"\\\\?\\Volume{1234}\\";
    v.mountPoints = {L"C:\\"};
    v.label = L"Windows";
    v.fileSystem = std::wstring(L"NTFS");
    v.totalBytes = std::uint64_t{500'000'000'000};
    v.freeBytes = std::uint64_t{40'000'000'000};
    v.diskNumbers = std::vector<std::uint32_t>{0};
    const Component c = volumeComponent(v);
    CHECK(c.id == L"storage/volume/C:\\");
    CHECK(c.name == L"Volume C: (Windows)");
    CHECK(is(c, L"volume.file_system", std::wstring(L"NTFS")));
    CHECK(is(c, L"volume.free_bytes", std::int64_t{40'000'000'000}));
    CHECK(is(c, L"volume.free_pct", 8.0));
    CHECK(is(c, L"volume.free_gb", 40.0));
    CHECK(is(c, L"volume.capacity_gb", 500.0));
    CHECK(is(c, L"volume.disks", std::wstring(L"Disk 0")));
    CHECK(is(c, L"volume.mount_points", std::wstring(L"C:\\")));
}

TEST_CASE("volume facts: unreadable space keeps the reason; zero size is not 0 % free") {
    VolumeSnapshot v;
    v.volumeName = L"\\\\?\\Volume{5678}\\";
    v.mountPoints = {L"D:\\Data\\"};
    v.totalBytes = Result<std::uint64_t>::fail(L"The device is not ready. (0x15)");
    v.freeBytes = Result<std::uint64_t>::fail(L"The device is not ready. (0x15)");
    Component c = volumeComponent(v);
    CHECK(c.name == L"Volume D:\\Data\\");
    CHECK(unavailableWith(c, L"volume.free_pct", L"not ready"));
    CHECK(unavailableWith(c, L"volume.free_bytes", L"not ready"));
    CHECK(unavailableWith(c, L"volume.disks", L"Not queried"));
    CHECK(!find(c, L"volume.label"));
    v.totalBytes = std::uint64_t{0};
    v.freeBytes = std::uint64_t{0};
    CHECK(unavailableWith(volumeComponent(v), L"volume.free_pct", L"size of 0"));
}

TEST_CASE("storage run summary: complete, partial with grouped reasons, nothing found") {
    std::vector<DiskSnapshot> disks{nvmeDisk(), nvmeDisk()};
    CHECK(summarizeStorageRun(disks, 1).outcome == RunOutcome::Completed);
    CHECK(summarizeStorageRun(disks, 1).message == L"2 disks, 1 volume.");
    disks[0].nvmeHealth = Result<NvmeHealthLog>::fail(L"Requires administrator rights");
    disks[1].nvmeHealth = Result<NvmeHealthLog>::fail(L"Requires administrator rights");
    disks.push_back(DiskSnapshot{});  // Descriptor "Not queried": could not be queried.
    const auto s = summarizeStorageRun(disks, 2);
    CHECK(s.outcome == RunOutcome::Partial);
    CHECK(s.message == L"3 disks, 2 volumes. NVMe health of 2 drives not read: Requires administrator rights. "
                       L"1 disk could not be queried.");
    CHECK(summarizeStorageRun({}, 0).outcome == RunOutcome::Partial);
    CHECK(summarizeStorageRun({}, 0).message.find(L"No physical disk") == 0);
}

// End to end on synthetic data: snapshot -> facts -> the shared storage rules.
#include "core/rules/rules.h"

namespace {
const Finding* findingFor(const std::vector<Finding>& fs, std::wstring_view ruleId) {
    for (const Finding& f : fs)
        if (f.ruleId == ruleId) return &f;
    return nullptr;
}
std::vector<Finding> evaluate(std::vector<Component> components) {
    Report r;
    r.components = std::move(components);
    r.runs.push_back({L"storage.devices", L"Drives and volumes", RunOutcome::Completed, 1, {}});
    return rules::evaluateRules(r);
}
}  // namespace

TEST_CASE("rules on storage facts: healthy NVMe drive is OK on every judged fact") {
    const auto fs = evaluate({diskComponent(nvmeDisk())});
    for (const wchar_t* id : {L"storage.nvme.critical-warning", L"storage.nvme.percentage-used",
                              L"storage.nvme.available-spare", L"storage.nvme.media-errors", L"storage.temperature"}) {
        const Finding* f = findingFor(fs, id);
        CHECK(f != nullptr);
        if (f) CHECK(f->status == Status::Ok);
    }
}

TEST_CASE("rules on storage facts: worn NVMe drive with warnings is confirmed") {
    DiskSnapshot d = nvmeDisk();
    NvmeHealthLog h = healthyLog();
    h.criticalWarning = kCriticalWarningSpare | kCriticalWarningReliability;
    h.availableSparePct = 5;
    h.percentageUsed = 104;
    h.mediaErrors = {7, 0};
    h.compositeTemperatureK = 273 + 83;  // Above WCTEMP (82 C) reported by Identify.
    d.nvmeHealth = Result<NvmeHealthLog>(h);
    const auto fs = evaluate({diskComponent(d)});
    CHECK(findingFor(fs, L"storage.nvme.critical-warning")->status == Status::Confirmed);
    CHECK(findingFor(fs, L"storage.nvme.percentage-used")->status == Status::Confirmed);
    CHECK(findingFor(fs, L"storage.nvme.available-spare")->status == Status::Confirmed);
    CHECK(findingFor(fs, L"storage.nvme.media-errors")->status == Status::Possible);
    CHECK(findingFor(fs, L"storage.temperature")->status == Status::Possible);
}

TEST_CASE("rules on storage facts: unreadable health log becomes 'could not verify' with the reason") {
    DiskSnapshot d = nvmeDisk();
    d.nvmeHealth = Result<NvmeHealthLog>::fail(L"Requires administrator rights (Tools > Restart as Administrator)");
    const auto fs = evaluate({diskComponent(d)});
    const Finding* f = findingFor(fs, L"storage.nvme.percentage-used");
    CHECK(f && f->status == Status::Unavailable);
    bool reasonShown = false;
    for (const Finding& x : fs)
        reasonShown = reasonShown || (x.status == Status::Unavailable &&
                                      (x.explanation.find(L"administrator") != std::wstring::npos ||
                                       x.title.find(L"administrator") != std::wstring::npos));
    CHECK(reasonShown);
}

TEST_CASE("rules on storage facts: low free space on a volume") {
    VolumeSnapshot v;
    v.mountPoints = {L"C:\\"};
    v.fileSystem = std::wstring(L"NTFS");
    v.totalBytes = std::uint64_t{500'000'000'000};
    v.freeBytes = std::uint64_t{20'000'000'000};  // 4 %
    v.diskNumbers = std::vector<std::uint32_t>{0};
    CHECK(findingFor(evaluate({volumeComponent(v)}), L"storage.volume.free-space")->status == Status::Possible);
    v.freeBytes = std::uint64_t{500'000'000};  // < 1 GiB
    CHECK(findingFor(evaluate({volumeComponent(v)}), L"storage.volume.free-space")->status == Status::Confirmed);
    v.freeBytes = std::uint64_t{200'000'000'000};
    CHECK(findingFor(evaluate({volumeComponent(v)}), L"storage.volume.free-space")->status == Status::Ok);
}

// --- ATA SMART ------------------------------------------------------------------------------
namespace {

AtaAttributeValue ataAttr(std::uint8_t id, std::uint8_t cur, std::uint64_t raw) {
    AtaAttributeValue a;
    a.id = id;
    a.flags = 0x0033;
    a.current = a.worst = cur;
    for (std::size_t i = 0; i < 6; ++i) a.raw[i] = static_cast<std::uint8_t>(raw >> (8 * i));
    return a;
}

DiskSnapshot sataDisk(const wchar_t* model, bool ssd) {
    DiskSnapshot d;
    d.number = 2;
    DeviceDescriptor desc;
    desc.busType = static_cast<std::uint32_t>(BusType::Sata);
    desc.vendorId = L"ATA";
    desc.productId = L"Descriptor name";
    desc.serialNumber = L"DESC-SERIAL";
    d.descriptor = desc;
    d.seekPenalty = !ssd;
    d.trimSupported = ssd;
    d.sizeBytes = std::uint64_t{1'000'204'886'016};
    AtaSnapshot a;
    a.transport = L"IOCTL_ATA_PASS_THROUGH";
    AtaIdentify id;
    id.model = model;
    id.serial = L"S3Z9NB0K123456X";
    id.firmware = L"SVT02B6Q";
    id.smartSupported = id.smartEnabled = true;
    a.identify = id;
    AtaSmartData data;
    data.attributes = {ataAttr(5, 100, 0),  ataAttr(9, 99, 1234),   ataAttr(12, 99, 56), ataAttr(177, 93, 70),
                       ataAttr(187, 100, 0), ataAttr(194, 67, 33),  ataAttr(199, 100, 0), ataAttr(241, 99, 19'531'250'000ull)};
    a.data = data;
    a.thresholds = std::vector<AtaThreshold>{{5, 10}, {9, 0}, {177, 5}};
    a.passed = true;
    d.ata = a;
    return d;
}

}  // namespace

TEST_CASE("disk facts: SATA SSD with SMART data feeds the ata.* facts") {
    const Component c = diskComponent(sataDisk(L"Samsung SSD 860 EVO 1TB", true));
    CHECK(c.name == L"Disk 2: Samsung SSD 860 EVO 1TB");  // IDENTIFY wins over the descriptor.
    CHECK(find(c, L"disk.model")->source == L"ATA IDENTIFY DEVICE");
    CHECK(is(c, L"disk.serial_masked", std::wstring(L"***********456X")));
    CHECK(is(c, L"disk.firmware", std::wstring(L"SVT02B6Q")));
    CHECK(is(c, L"smart.overall_passed", true));
    CHECK(is(c, L"ata.reallocated_sectors", std::int64_t{0}));
    CHECK(is(c, L"ata.reported_uncorrectable", std::int64_t{0}));
    CHECK(is(c, L"ata.crc_errors", std::int64_t{0}));
    CHECK(!find(c, L"ata.pending_sectors"));  // Attribute absent on this drive: no fact, no finding.
    CHECK(is(c, L"ata.failing_attributes", std::wstring()));
    CHECK(is(c, L"ata.ssd_life_remaining_pct", std::int64_t{93}));
    CHECK(find(c, L"ata.ssd_life_remaining_pct")->source.find(L"attribute 177") != std::wstring::npos);
    CHECK(is(c, L"disk.temperature_c", std::int64_t{33}));
    CHECK(is(c, L"ata.power_on_hours", std::int64_t{1234}));
    CHECK(is(c, L"ata.power_cycles", std::int64_t{56}));
    CHECK(is(c, L"ata.host_written_gb", 10000.0));
    CHECK(is(c, L"ata.transport", std::wstring(L"IOCTL_ATA_PASS_THROUGH")));
    const Property* row = find(c, L"ata.attr.005");
    CHECK(row && std::get<std::wstring>(row->value) ==
                     L"Reallocated Sectors Count: current 100, worst 100, threshold 10, raw 0x000000000000 (0 sectors)");
    CHECK(find(c, L"ata.attr.241") && find(c, L"ata.attr.241")->source.find(L"via IOCTL_ATA_PASS_THROUGH") != std::wstring::npos);
    CHECK(!find(c, L"disk.health_data"));
}

TEST_CASE("disk facts: ATA failing attribute and unknown vendor stay uninterpreted") {
    DiskSnapshot d = sataDisk(L"Generic SSD 1TB", true);
    d.ata->data->attributes[0] = ataAttr(5, 9, 0x0001'0000'0002ull);  // Below threshold 10, packed raw.
    const Component c = diskComponent(d);
    CHECK(is(c, L"ata.failing_attributes", std::wstring(L"5 Reallocated Sectors Count")));
    CHECK(unavailableWith(c, L"ata.reallocated_sectors", L"vendor-specific encoding"));
    CHECK(!find(c, L"ata.ssd_life_remaining_pct"));  // 177 is not known for this vendor.
    CHECK(!find(c, L"ata.host_written_gb"));
    CHECK(std::get<std::wstring>(find(c, L"ata.attr.177")->value).find(L"Vendor-specific attribute") == 0);
    CHECK(std::get<std::wstring>(find(c, L"ata.attr.005")->value).find(L"AT OR BELOW THRESHOLD") != std::wstring::npos);
}

TEST_CASE("disk facts: ATA thresholds or status unreadable keep their own reasons") {
    DiskSnapshot d = sataDisk(L"WDC WD40EFRX-68N32N0", false);
    d.ata->thresholds = Result<std::vector<AtaThreshold>>::fail(L"SMART threshold data failed its checksum");
    d.ata->passed = Result<bool>::fail(L"The drive's SMART status answer was not recognized");
    const Component c = diskComponent(d);
    CHECK(unavailableWith(c, L"ata.failing_attributes", L"checksum"));
    CHECK(unavailableWith(c, L"smart.overall_passed", L"not recognized"));
    CHECK(std::get<std::wstring>(find(c, L"ata.attr.005")->value).find(L"threshold unknown") != std::wstring::npos);
    CHECK(is(c, L"ata.reallocated_sectors", std::int64_t{0}));
}

TEST_CASE("disk facts: SATA SMART unreadable -> judged ATA keys unavailable with the reason") {
    DiskSnapshot d = sataDisk(L"WDC WD40EFRX-68N32N0", false);
    const std::wstring admin = L"Requires administrator rights (Tools > Restart as Administrator)";
    d.ata->identify = Result<AtaIdentify>::fail(admin);
    d.ata->data = Result<AtaSmartData>::fail(admin);
    const Component c = diskComponent(d);
    for (const wchar_t* k : {L"smart.overall_passed", L"ata.reallocated_sectors", L"ata.reported_uncorrectable",
                             L"ata.pending_sectors", L"ata.offline_uncorrectable", L"ata.crc_errors",
                             L"ata.failing_attributes"})
        CHECK(unavailableWith(c, k, L"administrator"));
    CHECK(c.name == L"Disk 2: Descriptor name");  // Falls back to the descriptor.

    d = sataDisk(L"WDC WD40EFRX-68N32N0", false);
    d.ata->identify->smartEnabled = false;
    CHECK(unavailableWith(diskComponent(d), L"ata.reallocated_sectors", L"SMART is turned off"));
    d.ata->identify->smartSupported = false;
    CHECK(unavailableWith(diskComponent(d), L"smart.overall_passed", L"does not support SMART"));
}

TEST_CASE("disk facts: USB bridge without SAT reports health data unavailable, no judged keys") {
    DiskSnapshot d = sataDisk(L"x", false);
    d.descriptor->busType = static_cast<std::uint32_t>(BusType::Usb);
    d.ata->viaUsbBridge = true;
    d.ata->transport = L"SAT ATA PASS-THROUGH (16) via IOCTL_SCSI_PASS_THROUGH";
    d.ata->identify = Result<AtaIdentify>::fail(L"The device rejected the command (sense key 5)");
    d.ata->data = Result<AtaSmartData>::fail(L"USB bridge doesn't pass SMART: The device rejected the command (sense key 5)");
    const Component c = diskComponent(d);
    CHECK(unavailableWith(c, L"disk.health_data", L"USB bridge doesn't pass SMART: The device rejected"));
    CHECK(!find(c, L"ata.reallocated_sectors") && !find(c, L"smart.overall_passed"));

    // Real report: the enclosure answers IDENTIFY for "KINGSTON SNV2S1000G" with SMART not supported.
    DiskSnapshot noSmart = sataDisk(L"KINGSTON SNV2S1000G", false);
    noSmart.descriptor->busType = static_cast<std::uint32_t>(BusType::Usb);
    noSmart.ata->viaUsbBridge = true;
    noSmart.ata->identify->smartSupported = false;
    const Component nc = diskComponent(noSmart);
    CHECK(unavailableWith(nc, L"disk.health_data", L"The USB enclosure reports that SMART is not supported"));
    CHECK(!unavailableWith(nc, L"disk.health_data", L"The drive does not support SMART"));
    CHECK(!find(nc, L"smart.overall_passed"));

    DiskSnapshot ok = sataDisk(L"Samsung SSD 860 EVO 1TB", true);  // A bridge that does pass SAT.
    ok.descriptor->busType = static_cast<std::uint32_t>(BusType::Usb);
    ok.ata->viaUsbBridge = true;
    CHECK(is(diskComponent(ok), L"ata.ssd_life_remaining_pct", std::int64_t{93}));
}

TEST_CASE("disk facts: IDENTIFY rotation rate fills in media type when seek penalty is unknown") {
    DiskSnapshot d = sataDisk(L"x", false);
    d.seekPenalty = Result<bool>::fail(L"Not supported");
    d.ata->identify->rotationRate = std::uint16_t{1};
    CHECK(is(diskComponent(d), L"disk.media_type", std::wstring(L"SSD")));
    d.ata->identify->rotationRate = std::uint16_t{7200};
    CHECK(is(diskComponent(d), L"disk.media_type", std::wstring(L"HDD")));
}

TEST_CASE("storage run summary: unreadable SATA SMART is partial, USB bridges are not") {
    std::vector<DiskSnapshot> disks{sataDisk(L"a", false), sataDisk(L"b", false)};
    CHECK(summarizeStorageRun(disks, 1).outcome == RunOutcome::Completed);
    disks[1].descriptor->busType = static_cast<std::uint32_t>(BusType::Usb);
    disks[1].ata->viaUsbBridge = true;
    disks[1].ata->data = Result<AtaSmartData>::fail(L"rejected");
    CHECK(summarizeStorageRun(disks, 1).outcome == RunOutcome::Completed);
    disks[0].ata->data = Result<AtaSmartData>::fail(L"Requires administrator rights");
    disks.push_back(nvmeDisk());
    disks.back().nvmeHealth = Result<NvmeHealthLog>::fail(L"Requires administrator rights");
    const auto s = summarizeStorageRun(disks, 1);
    CHECK(s.outcome == RunOutcome::Partial);
    CHECK(s.message == L"3 disks, 1 volume. SMART data of 1 drive not read: Requires administrator rights. "
                       L"NVMe health of 1 drive not read: Requires administrator rights.");
}

TEST_CASE("rules on storage facts: healthy SATA SSD is OK, worn HDD is flagged") {
    auto fs = evaluate({diskComponent(sataDisk(L"Samsung SSD 860 EVO 1TB", true))});
    for (const wchar_t* id : {L"storage.smart.overall", L"storage.ata.reallocated-sectors",
                              L"storage.ata.failing-attributes", L"storage.ata.ssd-life", L"storage.temperature"}) {
        const Finding* f = findingFor(fs, id);
        CHECK(f != nullptr);
        if (f) CHECK(f->status == Status::Ok);
    }
    CHECK(!findingFor(fs, L"storage.ata.pending-sectors"));

    DiskSnapshot worn = sataDisk(L"WDC WD40EFRX-68N32N0", false);
    worn.ata->data->attributes[0] = ataAttr(5, 9, 600);
    worn.ata->data->attributes[5] = ataAttr(194, 40, 61);
    worn.ata->passed = false;
    fs = evaluate({diskComponent(worn)});
    CHECK(findingFor(fs, L"storage.smart.overall")->status == Status::Confirmed);
    CHECK(findingFor(fs, L"storage.ata.reallocated-sectors")->status == Status::Possible);
    CHECK(findingFor(fs, L"storage.ata.failing-attributes")->status == Status::Confirmed);
    CHECK(findingFor(fs, L"storage.temperature")->status == Status::Possible);  // 61 C on an HDD.
}
