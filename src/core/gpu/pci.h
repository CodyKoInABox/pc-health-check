// PCI identity helpers for display adapters: hardware-ID parsing, vendor names and PCIe
// link speed names. Pure.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pchc::gpu {

inline constexpr std::uint32_t kVendorNvidia = 0x10DE;
inline constexpr std::uint32_t kVendorAmd = 0x1002;
inline constexpr std::uint32_t kVendorAmdAlt = 0x1022;
inline constexpr std::uint32_t kVendorIntel = 0x8086;
inline constexpr std::uint32_t kVendorMicrosoft = 0x1414;

struct PciIds {
    std::uint32_t vendorId = 0, deviceId = 0;
    std::optional<std::uint32_t> subsystemId;  // SUBSYS_ value as written (subsystem id << 16 | vendor)
    std::optional<std::uint32_t> revision;
};

// "PCI\VEN_10DE&DEV_2503&SUBSYS_397D1462&REV_A1" (any case, any order of the optional parts).
// Returns nullopt unless VEN_ and DEV_ are both present and valid hex.
std::optional<PciIds> parsePciHardwareId(std::wstring_view id);

// "NVIDIA", "AMD", "Intel", "Microsoft", or "Vendor 0x1234".
std::wstring vendorName(std::uint32_t vendorId);

// PCIe generation (1..6) as text, e.g. 4 -> "PCIe 4.0 (16 GT/s)". The SetupAPI link speed
// values (PCI_EXPRESS_LINK_SPEED: 1 = 2.5 GT/s ... 6 = 64 GT/s) and NVML link generations use
// the same numbering. Unknown values -> "Unknown (n)".
std::wstring pcieGenerationName(std::uint32_t generation);

}  // namespace pchc::gpu
