// Human-readable labels for the overview's fact keys, shown in the System tab. The keys stay
// stable (they are the data contract); the labels may be reworded freely.
#pragma once

#include <string_view>

namespace pchc::overview {

// The label for a known key, or the key itself so nothing is ever hidden.
std::wstring_view propertyLabel(std::wstring_view key);

}  // namespace pchc::overview
