// Pure comparison of two reports: what is new, what is gone, what got better or worse and by
// how much. No UI, no I/O, no clock. The engine never invents a number: a fact present in only
// one report is listed as such (never as zero), per-month rates appear only for counters where
// they mean something and only when the reports are far enough apart, and any lifetime
// projection is labelled as an estimate together with what it is based on.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/compare/metric_policy.h"
#include "core/model.h"

namespace pchc::compare {

enum class Direction { Neutral, Worse, Better };

enum class ChangeKind {
    FindingNew,         // A finding the older report did not have.
    FindingGone,        // A finding the newer report no longer has.
    FindingWorse,       // Same finding, higher severity.
    FindingBetter,      // Same finding, lower severity.
    FindingOther,       // Verified/unverified transitions and non-problem findings coming or going.
    HardwareAdded,
    HardwareRemoved,
    ValueChanged,       // Both reports have a readable value and it differs.
    OnlyInOneReport,    // The property exists in only one report.
    AvailabilityChanged // Readable in one report, unavailable in the other.
};

struct Change {
    Group group = Group::Other;
    ChangeKind kind = ChangeKind::ValueChanged;
    Direction direction = Direction::Neutral;
    bool notable = false;           // Shown prominently and counted in the headline.
    Category category = Category::System;
    std::wstring subject;           // Component or finding subject.
    std::wstring item;              // Property label or finding title.
    std::wstring before;            // Display text of the older value ("not in older report" when absent).
    std::wstring after;
    std::wstring delta;             // "+2 %", "was 3, now 5"... empty when not numeric.
    std::wstring note;              // Caveats, rates and labelled estimates.
    std::optional<double> numericDelta;     // new - old, for numeric changes.
    std::optional<double> ratePerMonth;     // In the property's unit per 30.44 days; only where meaningful.
    std::optional<double> estimatedMonthsLeft;  // Only for the labelled lifetime estimate.
    std::wstring key;               // Property key or finding rule id.
};

struct ReportInfo {
    std::wstring source;  // File name or other label the caller gave it; may be empty.
    std::wstring machine;
    std::wstring toolVersion;
    std::int64_t startedUnixMs = 0;
    std::int64_t finishedUnixMs = 0;
    bool elevated = false;
    std::size_t components = 0;
    std::size_t findings = 0;
};

struct Summary {
    int newProblems = 0;       // Findings that are new and are possible or confirmed problems.
    int worsened = 0;          // Existing findings that became more severe.
    int resolved = 0;          // Problem findings that are no longer reported.
    int improved = 0;          // Existing findings that became less severe.
    int hardwareAdded = 0;
    int hardwareRemoved = 0;
    int hardwareChanged = 0;
    int worseMetrics = 0;      // Notable numeric changes in the worse direction.
    int betterMetrics = 0;     // Notable numeric changes in the better direction.
    int otherNotable = 0;      // Notable changes that are neither (versions, settings...).
};

struct Comparison {
    ReportInfo older, newer;
    bool swapped = false;                      // The inputs were given newer-first and were put in time order.
    std::optional<std::int64_t> intervalMs;    // Between the start times; absent when either is unknown.
    std::vector<std::wstring> warnings;        // Things that limit how far the comparison can be trusted.
    Summary summary;
    std::vector<Change> changes;               // Sorted by group, then notable first.
};

// Orders the two reports by start time (the given order when that cannot be told) and compares.
Comparison compareReports(const Report& a, const Report& b);
// Same, remembering where each report came from (shown in the comparison's header).
Comparison compareReports(const Report& a, std::wstring labelA, const Report& b, std::wstring labelB);

// One sentence: "2 new problems, 1 resolved, 3 notable changes in values, 1 hardware change."
std::wstring headline(const Comparison& c);

// "62 days 4 h", "5 h 3 min" for the gap between the reports; "unknown" when it is not known.
std::wstring describeInterval(const Comparison& c);

// "Worse", "Better", "New", "Gone", "Added", "Removed", "Changed", "Not in older report"... The
// words carry the meaning, so colour is never the only signal.
std::wstring verdict(const Change& c);

}  // namespace pchc::compare
