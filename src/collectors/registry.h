#pragma once

#include <memory>
#include <vector>

#include "core/collector.h"

namespace pchc {

// Every collector the app knows about, in scan order. Collectors are added here
// one PR at a time (see docs/ARCHITECTURE.md, PR roadmap).
std::vector<std::unique_ptr<Collector>> createCollectors();

}  // namespace pchc
