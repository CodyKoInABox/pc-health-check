// The Overview page: one compact, CPU-Z-style table of the PC's main parts with a health word for
// each, plus its uptime and lifetime figures. Built only from a finished Report (facts and
// findings that other collectors produced); it probes nothing and invents nothing. The same model
// feeds the window and the HTML / text exports.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "core/model.h"

namespace pchc::dashboard {

// Page that holds a row's details; the window maps it to its navigation entry.
enum class Target : std::uint8_t { System, Processor, Memory, Storage, Graphics, Network, Stability, OsSecurity, Configuration, Lifetime,
                                   Power, Devices, Services, Findings, Log };

// Health of one part: the worst status of the findings about it, with the counts behind it.
struct Health {
    Status status = Status::Unavailable;  // Icon. Unavailable + no findings = "Not checked".
    std::wstring word;                    // "Good", "Possible problem", "Not checked"...
    std::size_t confirmed = 0, possible = 0, unavailable = 0, ok = 0;
    std::vector<std::size_t> findings;    // Indexes into Report::findings, most severe first.
};

struct Row {
    std::wstring item;   // "Processor", "Disk 0", "Uptime"...
    std::wstring value;  // One line: "Intel Core i9-9900K · 8 cores / 16 threads · 3.6 GHz base".
    Health health;       // Specs rows: from findings. Lifetime rows: the kind of figure (Counter, Event log, Estimate).
    Target target = Target::System;
    std::wstring source;  // Where the value comes from (shown in the details pane).
};

struct Section {
    std::wstring title;
    std::wstring meaning;  // Shown when the section header is selected.
    std::vector<Row> rows;
};

struct Dashboard {
    std::vector<Section> sections;
};

Dashboard buildDashboard(const Report& report);

// Health word rules, shared with the exports: Problem > Possible problem > Good (n not verified)
// > Not verified > Not checked.
Health healthFrom(const Report& report, const std::vector<std::size_t>& findings);

// Details pane text for a row: the value, why it has that health (each finding), the source.
std::wstring describeRow(const Report& report, const Row& row);

std::wstring_view targetName(Target t);  // "Processor", "Uptime & lifetime"...

// "15,711" (comma groups; locale independent).
std::wstring groupThousands(std::int64_t n);

}  // namespace pchc::dashboard
