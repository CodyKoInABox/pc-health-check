// Services: automatic services stopped with an error, Service Control Manager crash and start
// failure events, core Windows services set to Disabled, and services whose program is missing.
// Read-only: it never starts, stops, configures or deletes a service.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createServicesCollector();

}  // namespace pchc
