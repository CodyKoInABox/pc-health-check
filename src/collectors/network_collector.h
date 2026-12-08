// Network adapters: error and discard counters, media state, DHCP and DNS configuration, Wi-Fi
// signal and link rate, and driver reset events from the System log. Read-only; it sends no
// packet and runs no internet test.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createNetworkCollector();

}  // namespace pchc
