// The processor collector: identity, topology, caches, features, clocks, load, throttling
// signals, ACPI thermal zones and the active power plan.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createCpuCollector();

}  // namespace pchc
