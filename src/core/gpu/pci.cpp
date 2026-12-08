#include "core/gpu/pci.h"

#include "core/text.h"

namespace pchc::gpu {
namespace {

std::optional<std::uint32_t> hexField(std::wstring_view id, std::wstring_view tag, std::size_t digits) {
    for (std::size_t at = 0; at + tag.size() <= id.size(); ++at) {
        if (!equalsNoCase(id.substr(at, tag.size()), tag)) continue;
        const std::wstring_view v = id.substr(at + tag.size(), digits);
        if (v.size() != digits) return std::nullopt;
        std::uint32_t out = 0;
        for (wchar_t c : v) {
            unsigned d;
            if (c >= L'0' && c <= L'9') d = static_cast<unsigned>(c - L'0');
            else if (c >= L'a' && c <= L'f') d = static_cast<unsigned>(c - L'a' + 10);
            else if (c >= L'A' && c <= L'F') d = static_cast<unsigned>(c - L'A' + 10);
            else return std::nullopt;
            out = out * 16u + d;
        }
        return out;
    }
    return std::nullopt;
}

}  // namespace

std::optional<PciIds> parsePciHardwareId(std::wstring_view id) {
    if (id.size() < 4 || !equalsNoCase(id.substr(0, 4), L"PCI\\")) return std::nullopt;
    const auto ven = hexField(id, L"VEN_", 4), dev = hexField(id, L"DEV_", 4);
    if (!ven || !dev) return std::nullopt;
    PciIds p;
    p.vendorId = *ven;
    p.deviceId = *dev;
    p.subsystemId = hexField(id, L"SUBSYS_", 8);
    p.revision = hexField(id, L"REV_", 2);
    return p;
}

std::wstring vendorName(std::uint32_t vendorId) {
    switch (vendorId) {
        case kVendorNvidia: return L"NVIDIA";
        case kVendorAmd:
        case kVendorAmdAlt: return L"AMD";
        case kVendorIntel: return L"Intel";
        case kVendorMicrosoft: return L"Microsoft";
        case 0x5143: return L"Qualcomm";
        default: return L"Vendor " + hex(vendorId, 4);
    }
}

std::wstring pcieGenerationName(std::uint32_t generation) {
    switch (generation) {
        case 1: return L"PCIe 1.x (2.5 GT/s)";
        case 2: return L"PCIe 2.0 (5 GT/s)";
        case 3: return L"PCIe 3.0 (8 GT/s)";
        case 4: return L"PCIe 4.0 (16 GT/s)";
        case 5: return L"PCIe 5.0 (32 GT/s)";
        case 6: return L"PCIe 6.0 (64 GT/s)";
        default: return L"Unknown (" + std::to_wstring(generation) + L")";
    }
}

}  // namespace pchc::gpu
