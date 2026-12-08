// Graphics adapters: DXGI (name, ids, memory, VRAM use), SetupAPI (driver, PCIe link) and,
// for NVIDIA GPUs, NVML sensors (temperature and its limits, fan, clocks, power, clocks
// event reasons, ECC). AMD and Intel sensors are reported unavailable with the reason.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createGpuCollector();

}  // namespace pchc
