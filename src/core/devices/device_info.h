// Turns what the platform layer read about one present device into a report component.
// Pure: no Windows headers. The collector fills `DeviceSnapshot`; this decides keys, units,
// sources, privacy masking and what is unavailable and why.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/model.h"
#include "core/result.h"

namespace pchc::devices {

// Windows' signature verdict for an installed driver (Win32_PnPSignedDriver).
struct DriverSignature {
    bool isSigned = false;
    std::wstring signer;  // May be empty.
};

struct NetworkSnapshot {
    enum class Duplex : std::uint8_t { Unknown, Half, Full };
    bool wired = false;      // Ethernet (802.3) on a physical adapter.
    bool connected = false;  // Media is connected.
    Result<std::uint64_t> linkSpeedMbps;  // Negotiated speed.
    Result<std::uint64_t> maxSpeedMbps;   // Fastest speed the driver offers.
    Duplex duplex = Duplex::Unknown;
    std::optional<bool> speedForced;  // Speed/duplex setting is not "Auto Negotiation".
};

struct DeviceSnapshot {
    std::wstring instanceId;  // Only hashed into the component id; never reported.
    std::wstring className;   // Setup class name, e.g. "Net"; empty if Windows has none.
    std::wstring name;        // Friendly name, else device description.
    std::wstring manufacturer;
    std::vector<std::wstring> hardwareIds;  // Most specific first.
    std::wstring enumerator;                // "PCI", "USB", "ACPI", ...
    Result<std::uint32_t> problemCode;      // CM_Get_DevNode_Status.
    std::wstring driverProvider, driverVersion, infName;
    std::optional<std::int64_t> driverDateUnixMs;
    // Absent when signatures were not queried (or the device has no row); see the summary.
    std::optional<DriverSignature> signature;
    std::optional<NetworkSnapshot> network;
};

// Component category: where a finding about this class of device belongs in the Summary.
Category categoryForClass(const std::wstring& className);

// "devices/<16 hex>": one-way FNV-1a 64 of the lower-cased instance id, so reports of the same PC
// can be compared without printing instance ids (which can embed serial numbers).
std::wstring deviceComponentId(const std::wstring& instanceId);

// Bluetooth devices carry names their owners chose ("Ana's earbuds"); those are replaced by a
// generic name. Everything else keeps the name Windows shows.
std::wstring displayName(const DeviceSnapshot& d);

// Hardware ids can embed a Bluetooth address ("DEV_AABBCCDDEEFF"): the last three bytes are
// masked, keeping the vendor prefix.
std::wstring maskHardwareId(const std::wstring& id);

// Whole days from the driver date to `nowUnixMs`, or nullopt when the date is missing, before
// 1995 or in the future (a wrong date is not an age).
std::optional<std::int64_t> driverAgeDays(std::optional<std::int64_t> driverDateUnixMs, std::int64_t nowUnixMs);

// True for drivers published by Microsoft (inbox drivers).
bool isInboxProvider(const std::wstring& provider);

Component deviceComponent(const DeviceSnapshot& d, std::int64_t nowUnixMs);

// Largest speed in Mbps among the options of a driver's "*SpeedDuplex" setting, given as
// (registry value, display text). Value 0 (auto negotiation) and options without a recognizable
// speed are ignored; nullopt when no option names a speed.
std::optional<std::uint64_t> maxSpeedFromOptions(const std::vector<std::pair<std::wstring, std::wstring>>& options);

// What MSFT_NetAdapter says about one adapter (the platform layer copies the raw values).
struct NetAdapterRow {
    Result<std::int64_t> physicalMedium;  // NdisPhysicalMedium; 14 = IEEE 802.3 (Ethernet).
    std::optional<bool> isVirtual;
    Result<std::int64_t> mediaState;      // 1 = connected, 2 = disconnected.
    Result<bool> fullDuplex;
    Result<std::uint64_t> speedBitsPerSecond;
};

// Link state of an adapter. `maxSpeedMbps` and `speedForced` are left for the caller, which
// reads them from the driver's settings.
NetworkSnapshot networkFromAdapter(const NetAdapterRow& row);

// Roll-up component: how many devices were checked and how many have an actionable problem.
struct DeviceCounts {
    std::size_t total = 0;
    std::size_t problems = 0;  // Codes whose verdict is Possible or Confirmed.
};
// `signatureError` non-empty means driver signatures could not be read at all.
Component summaryComponent(const DeviceCounts& counts, const std::wstring& signatureError);

}  // namespace pchc::devices
