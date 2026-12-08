// Collector interface: one collector per data source family (SMART, event log, ...).
//
// Contract:
//  * Read-only. A collector must never change system state (no settings, no repair
//    commands, no writes outside the user's chosen export path).
//  * Honest. Anything it could not read is recorded as `Unavailable{reason}` or as an
//    `Unavailable` finding, never guessed or silently dropped.
//  * Cooperative. Long loops poll `ctx.cancelled()` and report progress.
//  * Isolated. A collector writes only to its own `CollectorOutput`; the runner merges
//    outputs, so collectors share no mutable state and may later run in parallel.
#pragma once

#include <atomic>
#include <string_view>

#include "core/model.h"

namespace pchc {

enum class Access : std::uint8_t {
    User,          // Full data without elevation.
    PrefersAdmin,  // Runs as a normal user with reduced data.
    RequiresAdmin  // Skipped (recorded as such) without elevation.
};

enum class Intensity : std::uint8_t {
    Passive,  // Default scan: reads existing state, negligible load.
    Active    // Benchmark / stress test: opt-in only, clearly labeled in the UI.
};

struct CollectorInfo {
    std::wstring_view id;    // Stable, e.g. L"storage.smart".
    std::wstring_view name;  // Shown in progress, e.g. L"Disk health (SMART / NVMe)".
    Category category = Category::System;
    Access access = Access::User;
    Intensity intensity = Intensity::Passive;
    unsigned weight = 1;  // Relative expected duration, for the overall progress bar.
};

class ProgressSink {
public:
    virtual ~ProgressSink() = default;
    // `fraction` is this collector's own progress in [0, 1].
    virtual void report(std::wstring_view message, double fraction) = 0;
};

struct CollectContext {
    bool elevated = false;
    const std::atomic<bool>* cancelFlag = nullptr;
    ProgressSink* progress = nullptr;

    bool cancelled() const { return cancelFlag && cancelFlag->load(std::memory_order_relaxed); }
    void step(std::wstring_view message, double fraction) const {
        if (progress) progress->report(message, fraction);
    }
};

struct CollectorOutput {
    std::vector<Component> components;
    std::vector<Finding> findings;
    RunOutcome outcome = RunOutcome::Completed;
    std::wstring message;  // Why it is Partial/Skipped/Failed, in plain language.
};

class Collector {
public:
    virtual ~Collector() = default;
    virtual const CollectorInfo& info() const noexcept = 0;
    virtual void collect(const CollectContext& ctx, CollectorOutput& out) = 0;
};

}  // namespace pchc
