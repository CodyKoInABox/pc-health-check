// What the network stack says about one physical adapter, and the pure arithmetic and decoding
// done on it: error and discard ratios, Wi-Fi signal quality, SSID masking, and whether a DNS
// server is on the local network. No Windows headers; the platform layer fills the snapshots.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace pchc::network {

enum class AdapterKind : std::uint8_t { Ethernet, WiFi, Other };
enum class MediaState : std::uint8_t { Connected, Disconnected, Unknown };

std::wstring_view adapterKindName(AdapterKind k);
std::wstring_view mediaStateName(MediaState s);

// The adapter's interface counters (MIB_IF_ROW2) since the adapter was last initialized, normally
// since boot. Unicast and non-unicast packet counts are the packets delivered or requested.
struct Counters {
    std::uint64_t inOctets = 0, outOctets = 0;
    std::uint64_t inUcastPkts = 0, inNUcastPkts = 0, outUcastPkts = 0, outNUcastPkts = 0;
    std::uint64_t inErrors = 0, outErrors = 0, inDiscards = 0, outDiscards = 0;
};

// Totals and shares of the traffic that was offered. Incoming traffic offered = delivered + errors +
// discards (the error and discard counters are packets that were not delivered); outgoing traffic
// offered = packets requested for transmission (that counter already includes the failed ones).
struct Rates {
    std::uint64_t packets = 0;  // Incoming delivered + outgoing requested.
    std::uint64_t errors = 0;   // InErrors + OutErrors.
    std::uint64_t discards = 0; // InDiscards + OutDiscards.
    std::optional<double> errorPct, discardPct;  // nullopt: no traffic at all, nothing to divide.
};
Rates rates(const Counters& c);

struct IpConfig {
    std::optional<bool> dhcpV4;  // nullopt: Windows did not say.
    std::size_t dnsLocal = 0;    // DNS servers on the local network (private, link-local, loopback).
    std::size_t dnsPublic = 0;
    bool defaultGateway = false;
};

// Wi-Fi association (WLAN_ASSOCIATION_ATTRIBUTES). The SSID is masked before it is stored.
struct WifiLink {
    std::wstring ssidMasked;          // "H***"
    std::uint32_t signalQuality = 0;  // 0..100
    std::uint32_t rxKbps = 0, txKbps = 0;
    std::wstring phy;                 // "802.11ax"; empty when unknown
};

struct AdapterSnapshot {
    std::wstring guid;         // Interface GUID, lower-case without braces; hashed into the component id.
    std::wstring description;  // "Intel(R) Ethernet Connection (17) I219-LM"
    std::wstring driverService;  // Windows service of its driver ("e1dexpress"); empty when unknown.
    AdapterKind kind = AdapterKind::Other;
    MediaState media = MediaState::Unknown;
    Counters counters;
    Result<IpConfig> ip;                 // Failure: GetAdaptersAddresses had no entry or failed.
    std::optional<Result<WifiLink>> wifi;  // Present for Wi-Fi adapters; failure says why nothing was read.
};

// "{ABCD...}" or "abcd..." -> lower-case without braces.
std::wstring normalizeGuid(std::wstring_view guid);

// First character and "***": enough for the owner to recognise it, not enough to identify a
// network. Empty or unreadable SSIDs give a placeholder, bytes are decoded as UTF-8.
std::wstring maskSsid(const std::vector<std::uint8_t>& ssid);

// WLAN_SIGNAL_QUALITY maps linearly from 0 (-100 dBm) to 100 (-50 dBm); Microsoft documents it.
double signalQualityToDbm(std::uint32_t quality);

// DOT11_PHY_TYPE: 4 "802.11a", 5 "802.11b", 6 "802.11g", 7 "802.11n", 8 "802.11ac", 9 "802.11ad",
// 10 "802.11ax", 11 "802.11be"; others give an empty string.
std::wstring phyName(std::uint32_t dot11PhyType);

enum class DnsKind : std::uint8_t { Local, Public, Placeholder, Invalid };
// Text form of an IPv4 or IPv6 address. Local: 10/8, 172.16/12, 192.168/16, 169.254/16, 127/8, ::1,
// fc00::/7, fe80::/10. Placeholder: fec0:0:0:ffff::1-3, the site-local entries Windows lists when
// no IPv6 DNS server is set; they are not real servers and are not counted.
DnsKind classifyDnsAddress(std::wstring_view address);

}  // namespace pchc::network
