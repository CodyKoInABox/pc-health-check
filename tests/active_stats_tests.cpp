#include <vector>

#include "core/active/disk_class.h"
#include "core/active/load_stats.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::active;

namespace {

LoadSample sample(double t, double mhz, double limit, double zone = -1) {
    LoadSample s;
    s.seconds = t;
    s.effectiveMHz = mhz;
    s.limitPct = limit;
    s.busyPct = 100.0;
    s.zoneC = zone < 0 ? Result<double>::fail(L"no zone") : Result<double>(zone);
    return s;
}

}  // namespace

TEST_CASE("active load stats: start clock, sustained clock and drop") {
    std::vector<LoadSample> v;
    for (int i = 0; i < 8; ++i) v.push_back(sample(i, i < 2 ? 4500 : 3600, i < 2 ? 100 : 80, 60 + i));
    const LoadStats s = summarizeLoad(v);
    CHECK(s.samples == 8);
    CHECK(s.startMHz && *s.startMHz == 4500);
    CHECK(s.sustainedMHz && *s.sustainedMHz == 3600);
    CHECK(s.dropPct && *s.dropPct == 20);
    CHECK(s.limitMinPct && *s.limitMinPct == 80);
    CHECK(s.limitedSharePct && *s.limitedSharePct == 75);
    CHECK(s.maxZoneC && *s.maxZoneC == 67);
    CHECK(s.busyPct && *s.busyPct == 100);
}

TEST_CASE("active load stats: a clock that rises is no drop; missing counters stay unavailable") {
    std::vector<LoadSample> v{sample(0, 3000, 100), sample(1, 3200, 100), sample(2, 3400, 100), sample(3, 3400, 100)};
    CHECK(*summarizeLoad(v).dropPct == 0);
    for (auto& s : v) s.effectiveMHz = Result<double>::fail(L"counter missing");
    const LoadStats s = summarizeLoad(v);
    CHECK(!s.dropPct && s.dropPct.error() == L"counter missing");
    CHECK(!s.maxZoneC && s.maxZoneC.error() == L"no zone");
    CHECK(!summarizeLoad({}).startMHz);
}

TEST_CASE("active load stats: temperature guard limit") {
    const double trips[] = {105.0, 98.0, 300.0};
    CHECK(zoneAbortLimitC(trips) == 93.0);
    const double implausible[] = {20.0, 400.0};
    CHECK(zoneAbortLimitC(implausible) == 90.0);
    CHECK(zoneAbortLimitC({}) == 90.0);
}

TEST_CASE("active disk class: bus and media decide the class") {
    CHECK(classifyDisk(L"NVMe", L"NVMe") == DiskClass::Nvme);
    CHECK(classifyDisk(L"SATA", L"SSD") == DiskClass::SataSsd);
    CHECK(classifyDisk(L"ATA", L"HDD") == DiskClass::Hdd);
    CHECK(classifyDisk(L"USB", L"SSD") == DiskClass::Unknown);
    CHECK(classifyDisk(L"RAID", L"HDD") == DiskClass::Unknown);
    CHECK(classifyDisk(L"SATA", L"") == DiskClass::Unknown);
    CHECK(!ballpark(DiskClass::Unknown));
    CHECK(ballpark(DiskClass::SataSsd)->floorMBps < ballpark(DiskClass::SataSsd)->typicalLowMBps);
    CHECK(ballpark(DiskClass::Nvme)->floorMBps > ballpark(DiskClass::SataSsd)->floorMBps);
}

TEST_CASE("active disk stats: throughput and random-read latency") {
    CHECK(*throughputMBps(1'000'000'000, 2.0) == 500.0);
    CHECK(!throughputMBps(0, 1.0));
    CHECK(!throughputMBps(10, 0.0));
    std::vector<double> lat;
    for (int i = 1; i <= 100; ++i) lat.push_back(i * 100.0);  // 0.1 .. 10 ms
    const auto s = summarizeRandomReads(lat, 2.0, 4096);
    CHECK(s.ok());
    CHECK(s->count == 100);
    CHECK(s->iops == 50.0);
    CHECK(s->medianMs == 5.0);
    CHECK(s->p99Ms == 9.9);
    CHECK(s->maxMs == 10.0);
    CHECK(!summarizeRandomReads({}, 1.0, 4096));
}
