#include "collectors/registry.h"

#include "collectors/config_collector.h"
#include "collectors/cpu_collector.h"
#include "collectors/devices_collector.h"
#include "collectors/gpu_collector.h"
#include "collectors/lifetime_collector.h"
#include "collectors/memory_collector.h"
#include "collectors/os_security_collector.h"
#include "collectors/power_collector.h"
#include "collectors/network_collector.h"
#include "collectors/services_collector.h"
#include "collectors/stability_collector.h"
#include "collectors/storage_collector.h"
#include "collectors/system_overview_collector.h"

namespace pchc {

std::vector<std::unique_ptr<Collector>> createCollectors() {
    std::vector<std::unique_ptr<Collector>> out;
    out.push_back(createSystemOverviewCollector());
    out.push_back(createCpuCollector());
    out.push_back(createMemoryCollector());
    out.push_back(std::make_unique<StorageCollector>());
    out.push_back(std::make_unique<StabilityCollector>());
    out.push_back(std::make_unique<DevicesCollector>());
    out.push_back(createGpuCollector());
    out.push_back(createOsSecurityCollector());
    out.push_back(std::make_unique<PowerCollector>());
    out.push_back(createConfigCollector());
    out.push_back(createServicesCollector());
    out.push_back(createNetworkCollector());
    out.push_back(createLifetimeCollector());
    return out;
}

}  // namespace pchc
