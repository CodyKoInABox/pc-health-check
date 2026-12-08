// Read-only device enumeration: SetupAPI / CfgMgr32 for present devices and their drivers,
// WMI for driver signatures and network link state, and the driver's own settings for the
// speeds a network adapter offers. Nothing here installs, enables, disables or changes a
// device or a driver.
#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "core/devices/device_info.h"
#include "core/result.h"

namespace pchc::platform {

struct PresentDevice {
    devices::DeviceSnapshot snapshot;
    // "{class guid}\0001": the device's driver key under HKLM\...\Control\Class, or empty.
    std::wstring driverKey;
};

// Every device Windows reports as present (not phantom/hidden ones), across all classes.
Result<std::vector<PresentDevice>> enumeratePresentDevices();

// Signature verdicts from Win32_PnPSignedDriver (readable without administrator rights),
// keyed by lower-cased instance id. The calling thread needs a ComApartment.
Result<std::unordered_map<std::wstring, devices::DriverSignature>> readDriverSignatures();

// Link state of every network adapter from MSFT_NetAdapter, keyed by lower-cased PnP instance
// id. The calling thread needs a ComApartment.
Result<std::unordered_map<std::wstring, devices::NetworkSnapshot>> readNetworkLinks();

struct SpeedSetting {
    Result<std::uint64_t> maxSpeedMbps;
    std::optional<bool> forced;  // Speed/duplex is not "Auto Negotiation".
};

// Reads the "*SpeedDuplex" setting of a network adapter's driver key (registry, read only).
SpeedSetting readSpeedSetting(const std::wstring& driverKey);

}  // namespace pchc::platform
