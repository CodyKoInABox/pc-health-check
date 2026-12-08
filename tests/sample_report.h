// A small, fully synthetic report used by the exporter tests. It exercises every value type,
// every status, tags, evidence, special characters and every collector outcome.
#pragma once

#include <cmath>
#include <limits>

#include "core/model.h"

namespace pchc::test {

inline Report makeSampleReport() {
    Report r;
    r.toolVersion = L"0.1.0";
    r.machineName = L"LAB-PC<1>";
    r.startedUnixMs = 1'000'000'000'123LL;   // 2001-09-09T01:46:40.123Z
    r.finishedUnixMs = 1'000'000'002'500LL;  // 2001-09-09T01:46:42.500Z
    r.elevated = true;

    Component disk;
    disk.id = L"storage/disk0";
    disk.category = Category::Storage;
    disk.name = L"Samsung SSD \"980\" 1TB";
    disk.properties.push_back({L"Power-on hours", Value{std::int64_t{12345}}, L"h", L"NVMe SMART/Health log (LID 02h)"});
    disk.properties.push_back({L"Temperature", Value{36.5}, L"\u00b0C", L"NVMe SMART/Health log (LID 02h)"});
    disk.properties.push_back({L"Removable", Value{false}, L"", L"STORAGE_DEVICE_DESCRIPTOR"});
    disk.properties.push_back({L"Firmware", Value{std::wstring{L"3B4QFXO7"}}, L"", L"IOCTL_STORAGE_QUERY_PROPERTY"});
    disk.properties.push_back(
        {L"Wear level", Value{Unavailable{L"Needs administrator rights."}}, L"%", L"NVMe SMART/Health log (LID 02h)"});
    r.components.push_back(disk);

    Component cpu;
    cpu.id = L"cpu/0";
    cpu.category = Category::Processor;
    cpu.name = L"Test CPU";
    cpu.properties.push_back({L"Die temperature", Value{Unavailable{}}, L"\u00b0C", L"none"});
    cpu.properties.push_back({L"Ratio", Value{std::numeric_limits<double>::quiet_NaN()}, L"", L"test"});
    r.components.push_back(cpu);

    Finding bad;
    bad.ruleId = L"storage.smart.reallocated-sectors";
    bad.category = Category::Storage;
    bad.status = Status::Confirmed;
    bad.tags = TagSet{Tag::Wear, Tag::Maintenance};
    bad.subject = L"Disk 0: Samsung SSD \"980\"";
    bad.title = L"Reallocated sectors: 24";
    bad.explanation = L"The drive has remapped bad sectors.\nThis is a sign of wear.";
    bad.recommendation = L"Back up the data and consider replacing the drive.";
    bad.evidence.push_back({L"SMART attribute 5", L"Reallocated_Sector_Ct raw=24"});
    r.findings.push_back(bad);

    Finding maybe;
    maybe.ruleId = L"memory.pagefile.small";
    maybe.category = Category::Memory;
    maybe.status = Status::Possible;
    maybe.tags = TagSet{Tag::Misconfiguration};
    maybe.subject = L"Page file";
    maybe.title = L"Page file is <small> & may limit crash dumps";
    maybe.explanation = L"Less than 1 GB is configured.";
    maybe.recommendation = L"";
    r.findings.push_back(maybe);

    Finding none;
    none.ruleId = L"cpu.temperature.read";
    none.category = Category::Thermal;
    none.status = Status::Unavailable;
    none.subject = L"CPU die temperature";
    none.title = L"CPU temperature could not be read";
    none.explanation = L"Reading it needs a kernel driver, which this tool does not ship.";
    r.findings.push_back(none);

    Finding fine;
    fine.ruleId = L"storage.smart.overall";
    fine.category = Category::Storage;
    fine.status = Status::Ok;
    fine.subject = L"Disk 0";
    fine.title = L"SMART overall status: passed";
    fine.evidence.push_back({L"NVMe critical warning", L"0x00"});
    r.findings.push_back(fine);

    r.runs.push_back({L"storage.smart", L"Drive health (SMART)", RunOutcome::Completed, 120, {}});
    r.runs.push_back({L"gpu.nvml", L"GPU sensors", RunOutcome::Skipped, 0, L"Needs administrator rights."});
    r.runs.push_back({L"events.whea", L"Hardware errors", RunOutcome::Failed, 7, L"Access is denied. (0x5)"});
    return r;
}

}  // namespace pchc::test
