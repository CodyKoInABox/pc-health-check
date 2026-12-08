// Summary model: regroups a report's findings into the sections of the Summary tab.
//
// Everything here is a plain regrouping or restatement of findings. Nothing is scored,
// weighted or estimated: a section is "the findings with status X" (or tag Y), a category
// headline is the counts of its findings, and a recommended action is the recommendation text
// of the findings that carry one.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/model.h"

namespace pchc {

enum class SectionId : std::uint8_t {
    Problems,            // Status Confirmed.
    NeedsAttention,      // Status Possible.
    Wear,                // Tag Wear, any status except Unavailable.
    Bottlenecks,         // Confirmed or Possible, tagged Bottleneck or (non-security) Misconfiguration.
    RecommendedActions,  // Distinct recommendations of Confirmed, Possible and Info findings.
    CouldNotVerify,      // Status Unavailable.
    WorkingFine,         // Status Ok.
};
inline constexpr std::size_t kSectionCount = 7;

struct SummaryItem {
    std::size_t finding = 0;  // Index into the findings the summary was built from.
    Status status = Status::Info;
    Category category = Category::System;
    std::wstring text;
};

struct SummarySection {
    SectionId id = SectionId::Problems;
    std::wstring title;    // "Problems", "Needs attention", ...
    std::wstring meaning;  // One line saying exactly which findings land here.
    std::vector<SummaryItem> items;
};

struct Summary {
    // Always kSectionCount sections, in display order. Empty ones have no items.
    std::vector<SummarySection> sections;
    const SummarySection& section(SectionId id) const { return sections[static_cast<std::size_t>(id)]; }
};

// True for findings the Bottlenecks section lists: a confirmed or possible problem that holds
// performance back or is a setting worth changing. Security settings stay in their own lists.
bool isBottleneck(const Finding& finding);

// Builds the sections from `findings`, optionally only the findings of one category.
// Item indexes always refer to `findings`, not to the filtered subset.
Summary buildSummary(const std::vector<Finding>& findings, std::optional<Category> only = std::nullopt);

// "2 problems · 1 possible · 3 not verified · 5 OK", or "Not checked" with no findings.
std::wstring categoryHeadline(const CategorySummary& counts);

// Plain-text details for the details pane: what it is, what it means, what to do, evidence.
// Uses CRLF line breaks so a Windows edit control shows it as is.
std::wstring describeFinding(const Finding& finding);

}  // namespace pchc
