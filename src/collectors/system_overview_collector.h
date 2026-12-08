// The system overview collector: OS, computer, firmware, platform security, CPU and memory.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createSystemOverviewCollector();

}  // namespace pchc
