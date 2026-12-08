#include "collectors/registry.h"

#include "collectors/system_overview_collector.h"

namespace pchc {

std::vector<std::unique_ptr<Collector>> createCollectors() {
    std::vector<std::unique_ptr<Collector>> collectors;
    collectors.push_back(createSystemOverviewCollector());
    return collectors;
}

}  // namespace pchc
