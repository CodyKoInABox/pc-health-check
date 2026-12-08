// Configuration and bottlenecks: programs that start with Windows, display refresh rate and
// scaling, Game Mode / GPU scheduling / visual effects, and NVMe PCIe links. Read-only: it
// lists settings and never changes one.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createConfigCollector();

}  // namespace pchc
