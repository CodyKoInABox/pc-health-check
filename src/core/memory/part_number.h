// The speed a memory kit is sold at, read from its part number. Enthusiast kits run at a
// standard (JEDEC) speed until an XMP / EXPO profile is enabled, and SMBIOS only reports the
// JEDEC speed, so the part number is the one place the faster profile shows. Pure.
//
// Only naming schemes the makers document are decoded; anything else gives nullopt, never a
// guess:
//   Kingston HyperX  KHX2933C15D4/8GX      -> 2933   (KHX<speed>C<CL>)
//   Kingston FURY    KF432C16BB/8          -> 3200   (KF<gen><speed/100>C<CL>; 26 = 2666, 29 = 2933)
//   G.Skill          F4-3200C16D-16GVK     -> 3200   (F4-/F5-<speed><CL letter>)
//   Corsair          CMK16GX4M2B3200C16    -> 3200   (...X4M/X5M<count><rev><speed>C<CL>)
//   Crucial Ballistix BL2K8G32C16U4B       -> 3200   (BL...G<speed/100>C<CL>)
//   TeamGroup        TF3D416G3200HC16FDC01 -> 3200   (...G<speed>HC<CL>)
#pragma once

#include <cstdint>
#include <optional>
#include <string_view>

namespace pchc::memory {

std::optional<std::uint32_t> kitSpeedFromPartNumber(std::wstring_view partNumber);

}  // namespace pchc::memory
