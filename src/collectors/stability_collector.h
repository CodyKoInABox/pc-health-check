// Stability history: System and Application event logs (WHEA, bug checks, unexpected
// shutdowns, storage and NTFS errors, display TDRs, application crashes), crash dump files
// and the Reliability Monitor index. Facts only; the stability rules judge them.
#pragma once

#include "core/collector.h"

namespace pchc {

class StabilityCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override;
    void collect(const CollectContext& ctx, CollectorOutput& out) override;
};

}  // namespace pchc
