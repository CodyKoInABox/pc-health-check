#include "core/network/network_report.h"

#include <map>
#include <set>

#include "core/format.h"
#include "core/rules/facts.h"
#include "core/text.h"

namespace pchc::network {
namespace {

namespace fact = rules::fact;

constexpr const wchar_t* kSrcTable = L"Network interface table (GetIfTable2)";
constexpr const wchar_t* kSrcAddresses = L"Network configuration (GetAdaptersAddresses)";
constexpr const wchar_t* kSrcWlan = L"Wireless LAN API (WlanQueryInterface)";
constexpr const wchar_t* kSrcEvents = L"System event log (NDIS and network driver events)";

std::wstring lower(std::wstring_view s) {
    std::wstring out(s);
    for (wchar_t& c : out)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return out;
}

struct Builder {
    Component c;
    Builder(std::wstring id, std::wstring name) : c{std::move(id), Category::Configuration, std::move(name), {}} {}
    void add(const wchar_t* key, Value v, const wchar_t* source, const wchar_t* unit = L"") {
        c.properties.push_back({key, std::move(v), unit, source});
    }
    void count(const wchar_t* key, std::uint64_t n, const wchar_t* source) { add(key, Value{static_cast<std::int64_t>(n)}, source); }
};

void addEvents(Builder& b, int resets, int linkLost, int days) {
    b.add(fact::kAdapterResets, Value{std::int64_t{resets}}, kSrcEvents);
    b.add(fact::kAdapterLinkLost, Value{std::int64_t{linkLost}}, kSrcEvents);
    b.add(fact::kAdapterEventDays, Value{std::int64_t{days}}, kSrcEvents, L"days");
}

void addAdapter(Builder& b, const AdapterSnapshot& a) {
    b.add(fact::kAdapterKind, Value{std::wstring(adapterKindName(a.kind))}, kSrcTable);
    b.add(fact::kAdapterMedia, Value{std::wstring(mediaStateName(a.media))}, kSrcTable);

    const Counters& c = a.counters;
    const Rates r = rates(c);
    b.count(fact::kAdapterPackets, r.packets, kSrcTable);
    b.count(L"adapter.in_errors", c.inErrors, kSrcTable);
    b.count(L"adapter.out_errors", c.outErrors, kSrcTable);
    b.count(L"adapter.in_discards", c.inDiscards, kSrcTable);
    b.count(L"adapter.out_discards", c.outDiscards, kSrcTable);
    b.count(fact::kAdapterErrors, r.errors, kSrcTable);
    b.count(fact::kAdapterDiscards, r.discards, kSrcTable);
    if (r.errorPct) b.add(fact::kAdapterErrorPct, Value{*r.errorPct}, kSrcTable, L"%");
    if (r.discardPct) b.add(fact::kAdapterDiscardPct, Value{*r.discardPct}, kSrcTable, L"%");
    b.add(L"adapter.in_bytes", Value{static_cast<std::int64_t>(c.inOctets)}, kSrcTable, L"B");
    b.add(L"adapter.out_bytes", Value{static_cast<std::int64_t>(c.outOctets)}, kSrcTable, L"B");

    if (a.ip) {
        if (a.ip->dhcpV4) b.add(fact::kAdapterDhcp, Value{*a.ip->dhcpV4}, kSrcAddresses);
        b.count(fact::kAdapterDnsLocal, a.ip->dnsLocal, kSrcAddresses);
        b.count(fact::kAdapterDnsPublic, a.ip->dnsPublic, kSrcAddresses);
        b.add(fact::kAdapterGateway, Value{a.ip->defaultGateway}, kSrcAddresses);
    } else if (a.media == MediaState::Connected) {
        b.add(fact::kAdapterDnsLocal, Value{Unavailable{a.ip.error()}}, kSrcAddresses);
    }

    if (a.wifi) {
        if (*a.wifi) {
            const WifiLink& w = **a.wifi;
            b.add(L"wifi.network", Value{w.ssidMasked}, kSrcWlan);
            b.add(fact::kWifiSignalQuality, Value{std::int64_t{w.signalQuality}}, kSrcWlan);
            b.add(fact::kWifiSignalDbm, Value{signalQualityToDbm(w.signalQuality)}, kSrcWlan, L"dBm");
            b.add(fact::kWifiRxMbps, Value{w.rxKbps / 1000.0}, kSrcWlan, L"Mbit/s");
            b.add(fact::kWifiTxMbps, Value{w.txKbps / 1000.0}, kSrcWlan, L"Mbit/s");
            if (!w.phy.empty()) b.add(L"wifi.standard", Value{w.phy}, kSrcWlan);
        } else {
            b.add(fact::kWifiSignalQuality, Value{Unavailable{a.wifi->error()}}, kSrcWlan);
        }
    }
}

}  // namespace

std::wstring networkComponentId(std::wstring_view key) {
    std::uint64_t h = 0xcbf29ce484222325ull;  // FNV-1a 64 offset basis
    for (unsigned char ch : wideToUtf8(lower(key))) {
        h ^= ch;
        h *= 0x100000001b3ull;  // FNV prime
    }
    static constexpr wchar_t kDigits[] = L"0123456789abcdef";
    std::wstring id(kNetworkIdPrefix);
    for (int shift = 60; shift >= 0; shift -= 4) id.push_back(kDigits[(h >> shift) & 0xF]);
    return id;
}

std::vector<Component> buildNetworkComponents(const NetworkInputs& in) {
    std::vector<Component> out;

    // --- Roll-up -------------------------------------------------------------------------
    Builder sum(L"network/summary", L"Network adapters");
    if (in.adapters) {
        std::uint64_t connected = 0;
        for (const AdapterSnapshot& a : *in.adapters) connected += a.media == MediaState::Connected ? 1 : 0;
        sum.count(fact::kNetAdapters, in.adapters->size(), kSrcTable);
        sum.count(fact::kNetConnectedAdapters, connected, kSrcTable);
    } else {
        sum.add(fact::kNetAdapters, Value{Unavailable{in.adapters.error()}}, kSrcTable);
    }
    if (in.events) {
        std::uint64_t events = 0;
        for (const NetworkEventGroup& g : *in.events) events += static_cast<std::uint64_t>(g.total());
        sum.count(fact::kNetEventCount, events, kSrcEvents);
        sum.add(fact::kAdapterEventDays, Value{std::int64_t{in.eventDays}}, kSrcEvents, L"days");
        if (in.eventsCapped) sum.add(L"network.events_capped", Value{true}, kSrcEvents);
    } else {
        sum.add(fact::kNetEventCount, Value{Unavailable{in.events.error()}}, kSrcEvents);
    }
    out.push_back(std::move(sum.c));

    // --- Adapters -------------------------------------------------------------------------
    std::set<std::wstring> matched;  // Event group keys that belong to an adapter.
    // Vendor drivers log under their service name, not the adapter's; such events belong to an
    // adapter only when it is the one adapter using that driver.
    std::map<std::wstring, int> serviceUsers;
    if (in.adapters)
        for (const AdapterSnapshot& a : *in.adapters)
            if (!a.driverService.empty()) ++serviceUsers[lower(a.driverService)];
    if (in.adapters) {
        for (const AdapterSnapshot& a : *in.adapters) {
            Builder b(networkComponentId(a.guid), a.description);
            addAdapter(b, a);
            if (in.events) {
                int resets = 0, linkLost = 0;
                for (const NetworkEventGroup& g : *in.events) {
                    const bool vendorDriver = g.adapterGuid.empty() && g.adapterName.empty();
                    const bool same = (!g.adapterGuid.empty() && g.adapterGuid == normalizeGuid(a.guid)) ||
                                      (g.adapterGuid.empty() && !g.adapterName.empty() && lower(g.adapterName) == lower(a.description)) ||
                                      (vendorDriver && !a.driverService.empty() && g.key == lower(a.driverService) &&
                                       serviceUsers[g.key] == 1);
                    if (!same) continue;
                    resets += g.resets;
                    linkLost += g.linkLost;
                    matched.insert(g.key);
                }
                addEvents(b, resets, linkLost, in.eventDays);
            }
            out.push_back(std::move(b.c));
        }
    }

    // --- Drivers that logged events but match no adapter ----------------------------------
    if (in.events) {
        for (const NetworkEventGroup& g : *in.events) {
            if (matched.count(g.key)) continue;
            Builder b(networkComponentId(L"driver:" + g.key), g.name);
            addEvents(b, g.resets, g.linkLost, in.eventDays);
            if (g.firstSeen) b.add(L"adapter.first_event", Value{formatUtc(*g.firstSeen)}, kSrcEvents);
            if (g.lastSeen) b.add(L"adapter.last_event", Value{formatUtc(*g.lastSeen)}, kSrcEvents);
            out.push_back(std::move(b.c));
        }
    }
    return out;
}

std::wstring propertyLabel(const std::wstring& key) {
    static const std::map<std::wstring, std::wstring> kLabels = {
        {L"network.adapters", L"Physical adapters"},
        {L"network.connected", L"With the link up"},
        {L"network.events_recent", L"Driver events in the System log"},
        {L"network.events_capped", L"Event list was cut short"},
        {L"adapter.kind", L"Type"},
        {L"adapter.media", L"Link"},
        {L"adapter.packets", L"Packets (received + sent)"},
        {L"adapter.in_errors", L"Receive errors"},
        {L"adapter.out_errors", L"Send errors"},
        {L"adapter.in_discards", L"Receive discards"},
        {L"adapter.out_discards", L"Send discards"},
        {L"adapter.errors", L"Errors (total)"},
        {L"adapter.discards", L"Discards (total)"},
        {L"adapter.error_pct", L"Share of packets in error"},
        {L"adapter.discard_pct", L"Share of packets discarded"},
        {L"adapter.in_bytes", L"Received since boot"},
        {L"adapter.out_bytes", L"Sent since boot"},
        {L"adapter.driver_resets", L"Adapter resets logged by Windows (NDIS 10400)"},
        {L"adapter.link_lost", L"Link-loss events (Intel Ethernet driver)"},
        {L"adapter.event_days", L"Event window"},
        {L"adapter.first_event", L"First event"},
        {L"adapter.last_event", L"Latest event"},
        {L"adapter.dhcp", L"IPv4 address from DHCP"},
        {L"adapter.dns_local", L"DNS servers on the local network"},
        {L"adapter.dns_public", L"Other DNS servers"},
        {L"adapter.gateway", L"Default gateway set"},
        {L"wifi.network", L"Wi-Fi network (name hidden)"},
        {L"wifi.signal_quality", L"Signal quality"},
        {L"wifi.signal_dbm", L"Signal strength (derived)"},
        {L"wifi.rx_mbps", L"Receive link rate"},
        {L"wifi.tx_mbps", L"Transmit link rate"},
        {L"wifi.standard", L"Wi-Fi standard"},
    };
    const auto it = kLabels.find(key);
    return it != kLabels.end() ? it->second : key;
}

}  // namespace pchc::network
