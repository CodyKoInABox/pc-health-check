// Windows side of the CPU collector: executes CPUID, reads the processor topology, power and
// performance-counter data. Interpretation lives in core/cpu (pure, unit-tested).
#pragma once

#include <cstdint>
#include <functional>
#include <vector>

#include "core/cpu/cpu_report.h"
#include "core/result.h"

namespace pchc::platform {

// The raw GetLogicalProcessorInformationEx(RelationAll) buffer, for cpu::parseTopology.
Result<std::vector<std::uint8_t>> logicalProcessorInformation();

// cpu::parseTopology on this process's buffer.
Result<cpu::Topology> processorTopology();

struct CpuSampling {
    unsigned samples = 5;
    unsigned intervalMs = 500;
};

// Reads everything the CPU report needs. Sampling the performance counters takes
// samples x intervalMs; `cancelled` is polled between samples. COM must be initialised on the
// calling thread (the ACPI zones come from WMI).
cpu::CpuRaw gatherCpuRaw(const CpuSampling& sampling, const std::function<bool()>& cancelled);

}  // namespace pchc::platform
