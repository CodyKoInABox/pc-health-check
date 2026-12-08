#include "collectors/storage_collector.h"

#include "core/storage/storage_facts.h"
#include "platform/storage.h"

namespace pchc {

const CollectorInfo& StorageCollector::info() const noexcept {
    // PrefersAdmin: descriptors, sizes and volumes work as a standard user; on most systems
    // the NVMe health log needs administrator rights.
    static const CollectorInfo kInfo{L"storage.devices", L"Drives and volumes", Category::Storage,
                                     Access::PrefersAdmin, Intensity::Passive, 3};
    return kInfo;
}

void StorageCollector::collect(const CollectContext& ctx, CollectorOutput& out) {
    ctx.step(L"Looking for drives", 0.0);
    const std::vector<std::uint32_t> numbers = platform::listPhysicalDisks();

    std::vector<storage::DiskSnapshot> disks;
    for (std::size_t i = 0; i < numbers.size(); ++i) {
        if (ctx.cancelled()) return;
        ctx.step(L"Reading disk " + std::to_wstring(numbers[i]),
                 0.8 * static_cast<double>(i) / static_cast<double>(numbers.size()));
        disks.push_back(platform::readDisk(numbers[i], ctx.elevated));
        out.components.push_back(storage::diskComponent(disks.back()));
    }

    if (ctx.cancelled()) return;
    ctx.step(L"Reading volumes", 0.85);
    const std::vector<storage::VolumeSnapshot> volumes = platform::readVolumes();
    for (const storage::VolumeSnapshot& v : volumes) out.components.push_back(storage::volumeComponent(v));

    const storage::StorageRunSummary summary = storage::summarizeStorageRun(disks, volumes.size());
    out.outcome = summary.outcome;
    out.message = summary.message;
    ctx.step(L"Done", 1.0);
}

}  // namespace pchc
