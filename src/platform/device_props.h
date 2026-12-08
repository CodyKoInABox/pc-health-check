// SetupAPI device property reads (SetupDiGetDevicePropertyW) shared by the device-class
// listings (display adapters, NVMe controllers). Read-only queries.
#pragma once

#include <windows.h>

#include <devpropdef.h>
#include <setupapi.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/result.h"

namespace pchc::platform::devprop {

// Values from devpkey.h / pciprop.h, spelled out so no INITGUID is needed.
inline constexpr GUID kDeviceKeys{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}};
inline constexpr GUID kDriverKeys{0xa8b865dd, 0x2e3d, 0x4094, {0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd6}};
inline constexpr GUID kPciKeys{0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}};
inline constexpr DEVPROPKEY kDeviceDesc{kDeviceKeys, 2}, kHardwareIds{kDeviceKeys, 3}, kCompatibleIds{kDeviceKeys, 4},
    kFriendlyName{kDeviceKeys, 14}, kBusNumber{kDeviceKeys, 23};
inline constexpr DEVPROPKEY kDriverDate{kDriverKeys, 2}, kDriverVersion{kDriverKeys, 3}, kDriverProvider{kDriverKeys, 9};
// DEVPKEY_Device_InstallDate (100), FirstInstallDate (101), LastArrivalDate (102).
inline constexpr GUID kInstallKeys{0x83da6326, 0x97a6, 0x4088, {0x94, 0x53, 0xa1, 0x92, 0x3f, 0x57, 0x3b, 0x29}};
inline constexpr DEVPROPKEY kInstallDate{kInstallKeys, 100}, kFirstInstallDate{kInstallKeys, 101}, kLastArrivalDate{kInstallKeys, 102};
inline constexpr DEVPROPKEY kCurrentLinkSpeed{kPciKeys, 9}, kCurrentLinkWidth{kPciKeys, 10}, kMaxLinkSpeed{kPciKeys, 11},
    kMaxLinkWidth{kPciKeys, 12};

// In every reader: nullopt = the device does not have this property; failure = the query failed.
std::optional<Result<std::wstring>> string(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key);  // First entry of a list.
std::optional<Result<std::vector<std::wstring>>> stringList(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key);
std::optional<Result<std::uint32_t>> uint32(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key);
std::optional<Result<std::int64_t>> fileTimeUnixMs(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key);

// The value when the device has it and the query worked.
template <class T>
std::optional<T> plain(std::optional<Result<T>> r) {
    if (r && *r) return **r;
    return std::nullopt;
}

}  // namespace pchc::platform::devprop
