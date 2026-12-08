#include "collectors/registry.h"

#include "collectors/stability_collector.h"
#include "collectors/storage_collector.h"

namespace pchc {

std::vector<std::unique_ptr<Collector>> createCollectors() {
    std::vector<std::unique_ptr<Collector>> out;
    out.push_back(std::make_unique<StorageCollector>());
    out.push_back(std::make_unique<StabilityCollector>());
    return out;
}

}  // namespace pchc
