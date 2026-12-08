// Battery and power management: battery capacity, wear, cycles and state, plus the active plan's
// processor limits, Fast Startup and sleep states. Facts only; the rules judge them.
#pragma once

#include "core/collector.h"

namespace pchc {

class PowerCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override;
    void collect(const CollectContext& ctx, CollectorOutput& out) override;
};

}  // namespace pchc
