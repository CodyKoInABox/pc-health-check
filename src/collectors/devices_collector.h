// Present devices with their drivers: class, maker, hardware id, driver provider/version/date,
// Device Manager problem code, driver signature and network link state. Facts only; the rules
// turn them into findings.
#pragma once

#include "core/collector.h"

namespace pchc {

class DevicesCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override;
    void collect(const CollectContext& ctx, CollectorOutput& out) override;
};

}  // namespace pchc
