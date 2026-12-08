#include "core/network/network_events.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::network;

namespace {

constexpr std::int64_t kDay = 86'400'000;
constexpr std::int64_t kNow = 1'800'000'000'000;

events::EventRecord record(const wchar_t* provider, std::uint32_t id,
                           std::initializer_list<std::pair<const wchar_t*, const wchar_t*>> data = {}, std::int64_t at = kNow) {
    events::EventRecord r;
    r.channel = L"System";
    r.provider = provider;
    r.eventId = id;
    r.timeUnixMs = at;
    for (const auto& [k, v] : data) r.data.emplace_back(k, v);
    return r;
}

NetworkEvent ndis(const wchar_t* guid, const wchar_t* name, std::int64_t ago) {
    return {NetworkEventKind::DriverReset, L"Microsoft-Windows-NDIS", guid, name, kNow - ago, 10400};
}

}  // namespace

TEST_CASE("network events: NDIS 10400 carries the adapter's GUID and name") {
    const auto e = classifyNetworkEvent(record(L"Microsoft-Windows-NDIS", 10400,
                                               {{L"IfGuid", L"{3D03B11E-98A0-4304-84E2-CD3AAE8EFE1D}"},
                                                {L"AdapterName", L"Intel(R) PRO/1000 MT Network Connection #2"},
                                                {L"ResetReason", L"1"}, {L"ResetCount", L"2"}}));
    CHECK(e && e->kind == NetworkEventKind::DriverReset);
    if (!e) return;
    CHECK(e->adapterGuid == L"3d03b11e-98a0-4304-84e2-cd3aae8efe1d");
    CHECK(e->adapterName == L"Intel(R) PRO/1000 MT Network Connection #2");
    CHECK(classifyNetworkEvent(record(L"Microsoft-Windows-NDIS", 10400, {{L"AdapterName", L"Foo"}})));
    CHECK(!classifyNetworkEvent(record(L"Microsoft-Windows-NDIS", 10400)));          // no adapter named
    CHECK(!classifyNetworkEvent(record(L"Microsoft-Windows-NDIS", 10401, {{L"AdapterName", L"Foo"}})));
}

TEST_CASE("network events: Intel Wi-Fi 5002 is a driver reset, Intel Ethernet 27 is a link loss") {
    const auto wifi = classifyNetworkEvent(record(L"Netwtw14", 5002));
    CHECK(wifi && wifi->kind == NetworkEventKind::DriverReset && wifi->adapterGuid.empty());
    CHECK(classifyNetworkEvent(record(L"Netwtw06", 5002)));
    CHECK(!classifyNetworkEvent(record(L"Netwtw14", 6062)));  // "LSO was triggered": informational
    CHECK(!classifyNetworkEvent(record(L"Netwtw14", 7021)));
    const auto eth = classifyNetworkEvent(record(L"e1dexpress", 27));
    CHECK(eth && eth->kind == NetworkEventKind::LinkLost);
    CHECK(classifyNetworkEvent(record(L"E1CEXPRESS", 27)));
}

TEST_CASE("network events: ids from unrelated providers are ignored") {
    CHECK(!classifyNetworkEvent(record(L"Microsoft-Windows-Kernel-Boot", 27)));
    CHECK(!classifyNetworkEvent(record(L"SomeService", 5002)));
    CHECK(!classifyNetworkEvent(record(L"e1", 27)));
    CHECK(!classifyNetworkEvent(record(L"e1dexpress", 32)));
    CHECK(!classifyNetworkEvent(record(L"Microsoft-Windows-NDIS", 27)));
}

TEST_CASE("network events: the query selects the three kinds from the System log") {
    const std::wstring q = networkEventQuery(30);
    CHECK(q.find(L"@Name='Microsoft-Windows-NDIS'") != std::wstring::npos);
    CHECK(q.find(L"EventID=10400") != std::wstring::npos);
    CHECK(q.find(L"EventID=5002") != std::wstring::npos);
    CHECK(q.find(L"EventID=27") != std::wstring::npos);
    CHECK(q.find(L"2592000000") != std::wstring::npos);
}

TEST_CASE("network events: NDIS events group per adapter by GUID, vendor events per driver") {
    const std::vector<NetworkEvent> events = {
        ndis(L"aaa", L"Intel(R) I219-LM", 1 * kDay),
        ndis(L"aaa", L"Intel(R) I219-LM", 2 * kDay),
        ndis(L"bbb", L"Realtek", 3 * kDay),
        ndis(L"aaa", L"Intel(R) I219-LM", 40 * kDay),  // outside the window
        {NetworkEventKind::DriverReset, L"Netwtw14", L"", L"", kNow - kDay, 5002},
        {NetworkEventKind::DriverReset, L"Netwtw14", L"", L"", kNow - 2 * kDay, 5002},
        {NetworkEventKind::DriverReset, L"Netwtw14", L"", L"", kNow - 3 * kDay, 5002},
        {NetworkEventKind::LinkLost, L"e1dexpress", L"", L"", kNow - kDay, 27},
    };
    const auto groups = groupNetworkEvents(events, kNow);
    CHECK(groups.size() == 4);
    if (groups.size() != 4) return;
    CHECK(groups[0].name == L"Intel Wi-Fi driver (Netwtw14)");  // 3 events, name order breaks ties with the I219's 2
    CHECK(groups[0].resets == 3);
    CHECK(groups[1].name == L"Intel(R) I219-LM");
    CHECK(groups[1].resets == 2 && groups[1].adapterGuid == L"aaa");
    CHECK(groups[1].firstSeen == kNow - 2 * kDay && groups[1].lastSeen == kNow - kDay);
    CHECK(groups[2].total() == 1);
    bool eth = false;
    for (const auto& g : groups) eth = eth || (g.name == L"Intel Ethernet driver (e1dexpress)" && g.linkLost == 1 && g.resets == 0);
    CHECK(eth);
}

TEST_CASE("network events: an NDIS event without a GUID groups by adapter name, case-insensitively") {
    const std::vector<NetworkEvent> events = {ndis(L"", L"Some Adapter", kDay), ndis(L"", L"SOME ADAPTER", 2 * kDay)};
    const auto groups = groupNetworkEvents(events, kNow);
    CHECK(groups.size() == 1);
    if (!groups.empty()) CHECK(groups[0].resets == 2);
    CHECK(groupNetworkEvents({}, kNow).empty());
}
