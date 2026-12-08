#include "core/compare/metric_policy.h"
#include "core/network/network_report.h"
#include "core/rules/facts.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::network;
namespace fact = pchc::rules::fact;

namespace {

AdapterSnapshot adapter(const wchar_t* guid, const wchar_t* name, AdapterKind kind = AdapterKind::Ethernet,
                        MediaState media = MediaState::Connected) {
    AdapterSnapshot a;
    a.guid = guid;
    a.description = name;
    a.kind = kind;
    a.media = media;
    a.counters.inUcastPkts = 1'000'000;
    a.counters.outUcastPkts = 500'000;
    a.counters.inOctets = 1'500'000'000;
    IpConfig ip;
    ip.dhcpV4 = true;
    ip.dnsLocal = 1;
    ip.dnsPublic = 1;
    ip.defaultGateway = true;
    a.ip = ip;
    return a;
}

const Component* find(const std::vector<Component>& cs, const std::wstring& id) {
    for (const Component& c : cs)
        if (c.id == id) return &c;
    return nullptr;
}

const Property* prop(const Component& c, const wchar_t* key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

std::int64_t num(const Component& c, const wchar_t* key) {
    const Property* p = prop(c, key);
    return p && std::holds_alternative<std::int64_t>(p->value) ? std::get<std::int64_t>(p->value) : -1;
}

NetworkInputs inputs(std::vector<AdapterSnapshot> adapters, std::vector<NetworkEventGroup> events = {}) {
    NetworkInputs in;
    in.adapters = std::move(adapters);
    in.events = std::move(events);
    return in;
}

NetworkEventGroup group(const wchar_t* key, const wchar_t* name, int resets, int linkLost, const wchar_t* guid = L"") {
    NetworkEventGroup g;
    g.key = key;
    g.name = name;
    g.adapterGuid = guid;
    g.resets = resets;
    g.linkLost = linkLost;
    g.firstSeen = 1'700'000'000'000;
    g.lastSeen = 1'700'100'000'000;
    return g;
}

}  // namespace

TEST_CASE("network report: the roll-up counts adapters and events") {
    const auto cs = buildNetworkComponents(inputs({adapter(L"aaa", L"One"), adapter(L"bbb", L"Two", AdapterKind::WiFi, MediaState::Disconnected)},
                                                  {group(L"x", L"Intel Wi-Fi driver (Netwtw14)", 3, 0)}));
    const Component* sum = find(cs, L"network/summary");
    CHECK(sum != nullptr);
    if (!sum) return;
    CHECK(num(*sum, fact::kNetAdapters) == 2);
    CHECK(num(*sum, fact::kNetConnectedAdapters) == 1);
    CHECK(num(*sum, fact::kNetEventCount) == 3);
}

TEST_CASE("network report: an adapter carries its counters, shares and configuration") {
    auto a = adapter(L"{AAA}", L"Intel(R) I219-LM");
    a.counters.inErrors = 150;
    a.counters.outDiscards = 20;
    const auto cs = buildNetworkComponents(inputs({a}));
    const Component* c = find(cs, networkComponentId(L"{AAA}"));
    CHECK(c != nullptr);
    if (!c) return;
    CHECK(c->name == L"Intel(R) I219-LM");
    CHECK(num(*c, fact::kAdapterPackets) == 1'500'000);
    CHECK(num(*c, fact::kAdapterErrors) == 150);
    CHECK(num(*c, fact::kAdapterDiscards) == 20);
    CHECK(prop(*c, fact::kAdapterErrorPct) != nullptr);
    CHECK(num(*c, fact::kAdapterDnsLocal) == 1);
    CHECK(std::get<bool>(prop(*c, fact::kAdapterDhcp)->value));
    CHECK(std::get<std::wstring>(prop(*c, fact::kAdapterMedia)->value) == L"Connected");
}

TEST_CASE("network report: an adapter without traffic has no ratio, not a zero one") {
    auto a = adapter(L"aaa", L"Idle");
    a.counters = {};
    const auto cs = buildNetworkComponents(inputs({a}));
    const Component* c = find(cs, networkComponentId(L"aaa"));
    CHECK(c && !prop(*c, fact::kAdapterErrorPct) && !prop(*c, fact::kAdapterDiscardPct));
}

TEST_CASE("network report: failed reads are unavailable with the reason, never zero") {
    auto a = adapter(L"aaa", L"Unreadable");
    a.ip = Result<IpConfig>::fail(L"No address entry for this adapter");
    a.wifi = Result<WifiLink>::fail(L"The WLAN service is not running");
    a.kind = AdapterKind::WiFi;
    const auto cs = buildNetworkComponents(inputs({a}));
    const Component* c = find(cs, networkComponentId(L"aaa"));
    CHECK(c != nullptr);
    if (!c) return;
    const Property* dns = prop(*c, fact::kAdapterDnsLocal);
    CHECK(dns && std::holds_alternative<Unavailable>(dns->value));
    const Property* sig = prop(*c, fact::kWifiSignalQuality);
    CHECK(sig && std::holds_alternative<Unavailable>(sig->value));
    CHECK(!prop(*c, fact::kAdapterDhcp));
}

TEST_CASE("network report: Wi-Fi link shows the masked name and derived dBm") {
    auto a = adapter(L"aaa", L"Wi-Fi card", AdapterKind::WiFi);
    WifiLink w;
    w.ssidMasked = L"H***";
    w.signalQuality = 70;
    w.rxKbps = 866'700;
    w.txKbps = 433'300;
    w.phy = L"802.11ac";
    a.wifi = w;
    const auto cs = buildNetworkComponents(inputs({a}));
    const Component* c = find(cs, networkComponentId(L"aaa"));
    CHECK(c != nullptr);
    if (!c) return;
    CHECK(std::get<std::wstring>(prop(*c, L"wifi.network")->value) == L"H***");
    CHECK(std::get<double>(prop(*c, fact::kWifiSignalDbm)->value) == -65.0);
    CHECK(std::get<double>(prop(*c, fact::kWifiRxMbps)->value) == 866.7);
}

TEST_CASE("network report: NDIS events attach to the adapter by GUID, others get their own component") {
    const auto cs = buildNetworkComponents(inputs({adapter(L"{AAA-1}", L"Intel I219"), adapter(L"bbb", L"Other NIC")},
                                                  {group(L"aaa-1", L"Intel I219", 4, 0, L"aaa-1"),
                                                   group(L"netwtw14", L"Intel Wi-Fi driver (Netwtw14)", 3, 0),
                                                   group(L"e1dexpress", L"Intel Ethernet driver (e1dexpress)", 0, 2)}));
    CHECK(cs.size() == 5);  // summary, 2 adapters, 2 driver-only
    const Component* a = find(cs, networkComponentId(L"{AAA-1}"));
    CHECK(a && num(*a, fact::kAdapterResets) == 4 && num(*a, fact::kAdapterLinkLost) == 0);
    const Component* b = find(cs, networkComponentId(L"bbb"));
    CHECK(b && num(*b, fact::kAdapterResets) == 0);  // events were read, none for this one
    const Component* w = find(cs, networkComponentId(L"driver:netwtw14"));
    CHECK(w && w->name == L"Intel Wi-Fi driver (Netwtw14)" && num(*w, fact::kAdapterResets) == 3);
    CHECK(w && !prop(*w, fact::kAdapterKind));
    const Component* e = find(cs, networkComponentId(L"driver:e1dexpress"));
    CHECK(e && num(*e, fact::kAdapterLinkLost) == 2);
}

TEST_CASE("network report: an unreadable System log writes no event counts at all") {
    NetworkInputs in;
    in.adapters = std::vector<AdapterSnapshot>{adapter(L"aaa", L"NIC")};
    in.events = Result<std::vector<NetworkEventGroup>>::fail(L"The event log API is not available");
    const auto cs = buildNetworkComponents(in);
    const Component* sum = find(cs, L"network/summary");
    CHECK(sum && std::holds_alternative<Unavailable>(prop(*sum, fact::kNetEventCount)->value));
    const Component* c = find(cs, networkComponentId(L"aaa"));
    CHECK(c && !prop(*c, fact::kAdapterResets));
}

TEST_CASE("network report: an unreadable adapter list is unavailable in the roll-up") {
    NetworkInputs in;
    in.adapters = Result<std::vector<AdapterSnapshot>>::fail(L"GetIfTable2 failed (5)");
    in.events = std::vector<NetworkEventGroup>{};
    const auto cs = buildNetworkComponents(in);
    CHECK(cs.size() == 1);
    CHECK(std::holds_alternative<Unavailable>(prop(cs[0], fact::kNetAdapters)->value));
}

TEST_CASE("network report: component ids are stable and case-insensitive") {
    CHECK(networkComponentId(L"ABC") == networkComponentId(L"abc"));
    CHECK(networkComponentId(L"abc") != networkComponentId(L"abd"));
    CHECK(networkComponentId(L"abc").size() == std::wstring(L"network/").size() + 16);
}

TEST_CASE("network report: property labels fall back to the key") {
    CHECK(propertyLabel(L"adapter.error_pct") == L"Share of packets in error");
    CHECK(propertyLabel(L"something.else") == L"something.else");
}

TEST_CASE("network report: the counters a comparison cares about have a policy, and the lifetime ones are monotonic") {
    for (const wchar_t* k : {L"adapter.errors", L"adapter.discards", L"adapter.driver_resets", L"adapter.link_lost", L"network.events_recent",
                             L"adapter.packets", L"adapter.error_pct", L"wifi.signal_quality"})
        CHECK(compare::findPolicy(k) != nullptr);
    const auto* errors = compare::findPolicy(L"adapter.errors");
    CHECK(errors && errors->monotonic);
    const auto* resets = compare::findPolicy(L"adapter.driver_resets");
    CHECK(resets && resets->windowed);
}

TEST_CASE("network report: vendor driver events attach to the one adapter using that driver") {
    // Real PC: "Intel Ethernet driver (e1dexpress)" showed up as its own pseudo-adapter next to the
    // I219-V it belongs to.
    AdapterSnapshot intel = adapter(L"aaa", L"Intel(R) Ethernet Connection (2) I219-V", AdapterKind::Ethernet, MediaState::Disconnected);
    intel.driverService = L"e1dexpress";
    AdapterSnapshot killer = adapter(L"bbb", L"Killer E2500 Gigabit Ethernet Controller");
    killer.driverService = L"e2xw10x64";
    const auto cs = buildNetworkComponents(inputs({intel, killer}, {group(L"aaa", L"Intel(R) Ethernet Connection (2) I219-V", 1, 0, L"aaa"),
                                                                    group(L"e1dexpress", L"Intel Ethernet driver (e1dexpress)", 0, 4)}));
    CHECK(cs.size() == 3);  // summary and the two adapters; no driver-only component
    const Component* a = find(cs, networkComponentId(L"aaa"));
    CHECK(a && num(*a, fact::kAdapterResets) == 1 && num(*a, fact::kAdapterLinkLost) == 4);
    CHECK(!find(cs, networkComponentId(L"driver:e1dexpress")));
}

TEST_CASE("network report: a driver shared by two adapters keeps its own component") {
    AdapterSnapshot one = adapter(L"aaa", L"Intel I219-V");
    AdapterSnapshot two = adapter(L"bbb", L"Intel I219-V #2");
    one.driverService = two.driverService = L"e1dexpress";
    const auto cs = buildNetworkComponents(inputs({one, two}, {group(L"e1dexpress", L"Intel Ethernet driver (e1dexpress)", 0, 4)}));
    const Component* e = find(cs, networkComponentId(L"driver:e1dexpress"));
    CHECK(e && num(*e, fact::kAdapterLinkLost) == 4);
    CHECK(num(*find(cs, networkComponentId(L"aaa")), fact::kAdapterLinkLost) == 0);
}
