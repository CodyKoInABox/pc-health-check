#include "core/active/disk_class.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/rules/thresholds.h"

namespace pchc::active {
namespace {

double round1(double v) { return std::round(v * 10.0) / 10.0; }
double round3(double v) { return std::round(v * 1000.0) / 1000.0; }

}  // namespace

DiskClass classifyDisk(std::wstring_view bus, std::wstring_view media) noexcept {
    if (bus == L"NVMe") return DiskClass::Nvme;
    const bool directBus = bus == L"SATA" || bus == L"ATA" || bus == L"SAS" || bus == L"SCSI";
    if (!directBus) return DiskClass::Unknown;
    if (media == L"SSD") return DiskClass::SataSsd;
    if (media == L"HDD") return DiskClass::Hdd;
    return DiskClass::Unknown;
}

std::wstring_view diskClassName(DiskClass c) noexcept {
    switch (c) {
        case DiskClass::Hdd: return L"Hard disk (HDD)";
        case DiskClass::SataSsd: return L"SATA SSD";
        case DiskClass::Nvme: return L"NVMe SSD";
        case DiskClass::Unknown: break;
    }
    return L"Unknown";
}

std::optional<ClassBallpark> ballpark(DiskClass c) noexcept {
    namespace t = rules::threshold;
    switch (c) {
        case DiskClass::Hdd: return ClassBallpark{t::kDiskHddTypicalLowMBps, t::kDiskHddTypicalHighMBps, t::kDiskHddFloorMBps};
        case DiskClass::SataSsd:
            return ClassBallpark{t::kDiskSataSsdTypicalLowMBps, t::kDiskSataSsdTypicalHighMBps, t::kDiskSataSsdFloorMBps};
        case DiskClass::Nvme: return ClassBallpark{t::kDiskNvmeTypicalLowMBps, t::kDiskNvmeTypicalHighMBps, t::kDiskNvmeFloorMBps};
        case DiskClass::Unknown: break;
    }
    return std::nullopt;
}

Result<double> throughputMBps(std::uint64_t bytes, double seconds) {
    if (bytes == 0) return Result<double>::fail(L"nothing was read");
    if (!(seconds > 0)) return Result<double>::fail(L"the run was too short to time");
    return round1(static_cast<double>(bytes) / 1e6 / seconds);
}

Result<LatencyStats> summarizeRandomReads(std::span<const double> latenciesUs, double seconds, std::uint32_t blockBytes) {
    if (latenciesUs.empty()) return Result<LatencyStats>::fail(L"no random reads completed");
    if (!(seconds > 0)) return Result<LatencyStats>::fail(L"the run was too short to time");
    std::vector<double> sorted(latenciesUs.begin(), latenciesUs.end());
    std::sort(sorted.begin(), sorted.end());
    const std::size_t n = sorted.size();
    const auto at = [&](double q) {
        const auto i = static_cast<std::size_t>(std::ceil(q * static_cast<double>(n))) ;
        return sorted[std::min(n - 1, i == 0 ? 0 : i - 1)];
    };
    LatencyStats s;
    s.count = n;
    s.iops = round1(static_cast<double>(n) / seconds);
    s.mbps = round1(static_cast<double>(n) * blockBytes / 1e6 / seconds);
    s.medianMs = round3(at(0.5) / 1000.0);
    s.p99Ms = round3(at(0.99) / 1000.0);
    s.maxMs = round3(sorted.back() / 1000.0);
    return s;
}

}  // namespace pchc::active
