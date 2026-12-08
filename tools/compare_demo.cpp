// Writes two synthetic reports (an older and a newer one, ~6 months apart) to demonstrate and
// manually test report comparison:  pchc_compare_demo <output directory>
// The data is invented for the demo; nothing is read from the machine it runs on.
#include <cstdio>
#include <fstream>
#include <string>

#include "core/export/report_export.h"
#include "core/model.h"

using namespace pchc;

namespace {

Property p(const wchar_t* key, Value v, const wchar_t* unit = L"") { return {key, std::move(v), unit, L"demo data"}; }
Value i(std::int64_t v) { return Value{v}; }
Value d(double v) { return Value{v}; }
Value s(const wchar_t* v) { return Value{std::wstring(v)}; }

Component comp(const wchar_t* id, Category c, const wchar_t* name, std::vector<Property> props) {
    Component k;
    k.id = id;
    k.category = c;
    k.name = name;
    k.properties = std::move(props);
    return k;
}

Finding finding(const wchar_t* rule, Category c, Status st, const wchar_t* subject, const wchar_t* title, const wchar_t* why = L"",
                const wchar_t* fix = L"") {
    Finding f;
    f.ruleId = rule;
    f.category = c;
    f.status = st;
    f.subject = subject;
    f.title = title;
    f.explanation = why;
    f.recommendation = fix;
    return f;
}

Report build(bool newer) {
    Report r;
    r.toolVersion = L"0.1.0";
    r.machineName = L"DEMO-DESKTOP";
    r.startedUnixMs = newer ? 1'796'000'000'000LL : 1'780'200'000'000LL;  // ~183 days apart.
    r.finishedUnixMs = r.startedUnixMs + 41'000;
    r.elevated = true;

    r.components.push_back(comp(L"storage/disk-1111aaaa", Category::Storage, L"Disk 0: Demo NVMe 1TB",
                                {p(L"disk.model", s(L"Demo NVMe 1TB")), p(L"disk.capacity_gb", d(1000.2), L"GB"),
                                 p(L"nvme.percentage_used", i(newer ? 14 : 8), L"%"), p(L"nvme.power_on_hours", i(newer ? 5600 : 1200), L"h"),
                                 p(L"nvme.data_written_gb", i(newer ? 61000 : 24000), L"GB"), p(L"nvme.media_errors", i(0)),
                                 p(L"disk.temperature_c", d(newer ? 41 : 38), L"\u00b0C"), p(L"disk.firmware", s(newer ? L"3B2QGXA7" : L"3B2QGXA6"))}));
    if (!newer)
        r.components.push_back(comp(L"storage/disk-2222bbbb", Category::Storage, L"Disk 1: Old Demo HDD 2TB",
                                    {p(L"disk.model", s(L"Old Demo HDD 2TB")), p(L"disk.capacity_gb", d(2000.4), L"GB"),
                                     p(L"ata.reallocated_sectors", i(0)), p(L"ata.power_on_hours", i(41000), L"h")}));
    r.components.push_back(comp(L"storage/disk-3333cccc", Category::Storage, L"Disk 2: Demo SATA SSD 500GB",
                                {p(L"disk.model", s(L"Demo SATA SSD 500GB")), p(L"disk.capacity_gb", d(500.1), L"GB"),
                                 p(L"ata.reallocated_sectors", i(newer ? 3 : 0)), p(L"ata.pending_sectors", i(newer ? 1 : 0)),
                                 p(L"ata.ssd_life_remaining_pct", i(newer ? 91 : 96), L"%"), p(L"ata.power_on_hours", i(newer ? 22300 : 17900), L"h")}));
    r.components.push_back(comp(L"storage/volume/C:\\", Category::Storage, L"Volume C:",
                                {p(L"volume.free_pct", d(newer ? 18.4 : 41.0), L"%"), p(L"volume.free_gb", d(newer ? 183.9 : 409.6), L"GB"),
                                 p(L"volume.capacity_gb", d(1000.2), L"GB")}));
    r.components.push_back(comp(L"gpu/0", Category::Graphics, L"Demo GPU RTX",
                                {p(L"gpu.name", s(L"Demo GPU RTX")), p(L"gpu.driver_version", s(newer ? L"32.0.15.8157" : L"32.0.15.6094")),
                                 p(L"gpu.temperature_c", d(newer ? 64 : 58), L"\u00b0C"), p(L"gpu.utilization_percent", d(newer ? 3 : 41), L"%")}));
    r.components.push_back(comp(L"memory/module/0", Category::Memory, L"Module DIMM_A1",
                                {p(L"memory.module_slot", s(L"DIMM_A1")), p(L"memory.module_size_gib", i(16), L"GiB"),
                                 p(L"memory.module_part_number", s(L"DEMO-DDR5-6000"))}));
    r.components.push_back(comp(L"memory/module/1", Category::Memory, L"Module DIMM_B1",
                                {p(L"memory.module_slot", s(L"DIMM_B1")), p(L"memory.module_size_gib", i(16), L"GiB"),
                                 p(L"memory.module_part_number", s(L"DEMO-DDR5-6000"))}));
    if (newer)
        r.components.push_back(comp(L"memory/module/2", Category::Memory, L"Module DIMM_A2",
                                    {p(L"memory.module_slot", s(L"DIMM_A2")), p(L"memory.module_size_gib", i(16), L"GiB"),
                                     p(L"memory.module_part_number", s(L"DEMO-DDR5-6000"))}));
    r.components.push_back(comp(L"memory/commit", Category::Memory, L"Commit and page file",
                                {p(L"memory.commit_pct", d(newer ? 71.2 : 38.5), L"%"), p(L"memory.installed_gib", i(newer ? 48 : 32), L"GiB")}));
    r.components.push_back(comp(L"system/os", Category::System, L"Windows",
                                {p(L"os.build", s(newer ? L"26100.7462" : L"26100.4061")), p(L"os.edition", s(L"Windows 11 Pro")),
                                 p(L"os.uptime", i(newer ? 3600 : 640000), L"s")}));
    r.components.push_back(comp(L"system/firmware", Category::System, L"Firmware",
                                {p(L"bios.version", s(newer ? L"F14c" : L"F12")), p(L"bios.date", s(newer ? L"2026-09-30" : L"2025-11-02"))}));
    r.components.push_back(comp(L"events", Category::Stability, L"Event log",
                                {p(L"events.window_days", i(30), L"days"), p(L"events.bugchecks", i(newer ? 2 : 0)),
                                 p(L"events.app_crashes", i(newer ? 9 : 3)), p(L"events.disk_errors", i(0))}));
    r.components.push_back(comp(L"battery/0", Category::Battery, L"Battery 0",
                                {p(L"battery.wear_pct", d(newer ? 13.2 : 9.5), L"%"), p(L"battery.charge_pct", d(newer ? 100 : 63), L"%"),
                                 p(L"battery.full_charge_capacity_mwh", i(newer ? 51800 : 54200), L"mWh")}));
    if (newer) {
        r.components.back().properties.push_back(p(L"battery.cycle_count", i(212)));
        r.components.push_back(comp(L"devices/aa11bb22cc33dd44", Category::System, L"USB Capture Card", {p(L"driver.version", s(L"10.0.1"))}));
    }
    r.components.push_back(comp(L"devices/0123456789abcdef", Category::System, L"Demo Wi-Fi 7 Adapter",
                                {p(L"driver.version", s(newer ? L"23.60.0.7" : L"23.30.0.4"))}));

    r.findings.push_back(finding(L"os.updates.recent", Category::OsIntegrity, Status::Ok, L"Windows Update", L"Windows is up to date"));
    r.findings.push_back(finding(L"memory.commit-ok", Category::Memory, Status::Ok, L"Commit charge", L"Commit charge has headroom"));
    r.findings.push_back(finding(L"storage.smart.healthy", Category::Storage, Status::Ok, L"Disk 0: Demo NVMe 1TB", L"SMART reports no problems"));
    if (!newer) {
        r.findings.push_back(finding(L"memory.pagefile-small", Category::Memory, Status::Possible, L"Page file",
                                     L"The page file is much smaller than installed memory",
                                     L"A fixed 512 MB page file can limit crash dumps.", L"Let Windows manage the page file size."));
    } else {
        r.findings.push_back(finding(L"storage.smart.reallocated-sectors", Category::Storage, Status::Confirmed, L"Disk 2: Demo SATA SSD 500GB",
                                     L"Reallocated sectors: 3", L"The drive has remapped bad sectors.", L"Back up the data and plan to replace the drive."));
        r.findings.push_back(finding(L"storage.smart.pending-sectors", Category::Storage, Status::Possible, L"Disk 2: Demo SATA SSD 500GB",
                                     L"1 sector is waiting to be remapped"));
        r.findings.push_back(finding(L"stability.bugchecks", Category::Stability, Status::Confirmed, L"Event log",
                                     L"2 blue screens in the last 30 days"));
        r.findings.push_back(finding(L"storage.volume.low-space", Category::Storage, Status::Possible, L"Volume C:", L"Free space is 18 %"));
    }
    return r;
}

bool write(const std::string& path, const Report& r) {
    std::ofstream f(path, std::ios::binary);
    f << exporting::toJson(r);
    return static_cast<bool>(f);
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: pchc_compare_demo <output directory>\n");
        return 1;
    }
    const std::string dir = argv[1];
    if (!write(dir + "/demo-report-older.json", build(false)) || !write(dir + "/demo-report-newer.json", build(true))) {
        std::fprintf(stderr, "could not write to %s\n", dir.c_str());
        return 2;
    }
    std::printf("wrote demo-report-older.json and demo-report-newer.json to %s\n", dir.c_str());
    return 0;
}
