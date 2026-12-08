// Drives and volumes: physical disk descriptors, NVMe identify + SMART/health log, and
// fixed volumes with free space. Facts only; the rules turn them into findings.
#pragma once

#include "core/collector.h"

namespace pchc {

class StorageCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override;
    void collect(const CollectContext& ctx, CollectorOutput& out) override;
};

}  // namespace pchc
