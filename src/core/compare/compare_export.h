// HTML and text renderings of a comparison, in the same style as the report exporters:
// self-contained HTML (inline CSS, no scripts, no external references, everything escaped) and
// a fixed-layout text. Worse and better are always spelled out in words; colour only backs them up.
#pragma once

#include <string>

#include "core/compare/diff.h"

namespace pchc::compare {

std::string toHtml(const Comparison& comparison);
std::string toText(const Comparison& comparison);

// "PC-Health-Check_compare_<machine>_<yyyymmdd>-<yyyymmdd>.<ext>" from the two start dates (UTC).
std::wstring suggestedComparisonFileName(const Comparison& comparison, std::wstring_view ext);

}  // namespace pchc::compare
