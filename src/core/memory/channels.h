// Memory channel population inferred from SMBIOS slot names (type 17 Device/Bank Locator).
//
// SMBIOS has no "channel" field, so this is a heuristic and is only ever reported as *likely*:
// boards name slots "ChannelA-DIMM0", "DIMM_A1", "P0 CHANNEL B", "Controller0-ChannelB-DIMM1"...,
// and the letter (or digit) after CHANNEL / DIMM_ identifies the channel. Names such as "DIMM1"
// or "Bottom-Slot 1(left)" identify nothing and give no answer. Soldered memory (LPDDR, "Row of
// chips") has its own channel structure that SMBIOS does not describe, so it gives no answer either.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "core/smbios.h"

namespace pchc::memory {

// "A", "B", "P1-A"... or nullopt when neither locator names a channel.
std::optional<std::wstring> channelOf(std::wstring_view deviceLocator, std::wstring_view bankLocator);

struct ChannelLayout {
    unsigned modules = 0;              // Populated modules.
    unsigned slots = 0;                // Slots the firmware reports (>= modules).
    std::vector<std::wstring> channels;  // Distinct channels with a module, sorted.
};

// Unavailable with the reason when the layout cannot be inferred.
Result<ChannelLayout> inferChannels(const std::vector<SmbiosMemoryDevice>& populated, unsigned slots);

// "Dual channel likely (A, B)", "Single channel (one module)", "Single channel likely (A)".
std::wstring describeLayout(const ChannelLayout& l);

// Single-channel operation with free slots left: a possible bandwidth bottleneck.
bool singleChannelWithFreeSlots(const ChannelLayout& l);

}  // namespace pchc::memory
