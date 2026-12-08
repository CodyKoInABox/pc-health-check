// Runs a set of collectors sequentially and merges their outputs into one Report.
// Synchronous and Windows-free: the UI calls it from a worker thread, tests call it directly.
#pragma once

#include <atomic>
#include <functional>
#include <span>
#include <string>

#include "core/collector.h"
#include "core/model.h"

namespace pchc {

struct ProgressUpdate {
    std::size_t index = 0;  // Zero-based collector index.
    std::size_t count = 0;
    std::wstring collectorName;
    std::wstring message;
    double overall = 0.0;  // [0, 1], weighted by CollectorInfo::weight, never decreases.
};

using ProgressFn = std::function<void(const ProgressUpdate&)>;

struct RunOptions {
    bool elevated = false;
    bool includeActiveTests = false;  // Benchmarks / stress tests: explicit opt-in.
    std::wstring toolVersion = {};
    std::wstring machineName = {};  // Shown in reports and used in default file names.
};

// Never throws because of a collector: exceptions become RunOutcome::Failed.
Report runDiagnosis(std::span<Collector* const> collectors, const RunOptions& options,
                    const std::atomic<bool>& cancel, const ProgressFn& onProgress);

}  // namespace pchc
