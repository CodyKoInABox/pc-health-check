#include "core/network/network_report.h"
#include "core/rules/facts.h"
#include "core/rules/network.h"
#include "core/rules/rules.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

constexpr Status kNone = static_cast<Status>(255);

Component adapterComponent(std::initializer_list<Kv> facts, const wchar_t* name = L"Intel I219") {
    Component c = component(Category::Configuration, name, facts);
    c.id = network::networkComponentId(name);
    return c;
}

const Finding* run(std::initializer_list<Kv> facts, const wchar_t* id, std::vector<Finding>& keep) {
    keep = evaluateRules(reportOf({adapterComponent(facts)}));
    return find(keep, id);
}

Status status(std::initializer_list<Kv> facts, const wchar_t* id) {
    std::vector<Finding> keep;
    const Finding* f = run(facts, id, keep);
    return f ? f->status : kNone;
}

Component summary(std::initializer_list<Kv> facts) {
    Component c = component(Category::Configuration, L"Network adapters", facts);
    c.id = L"network/summary";
    return c;
}

}  // namespace

TEST_CASE("network rules: errors need a count and a share before they are possible") {
    // 150 errors in 1.5M packets: 0.01%, under the share.
    CHECK(status({{fact::kAdapterErrors, i(150)}, {fact::kAdapterDiscards, i(0)}, {fact::kAdapterPackets, i(1'500'000)}, {fact::kAdapterErrorPct, d(0.01)}},
                 L"network.error-counters") == Status::Info);
    // 2,000 errors in 1.5M: 0.13%.
    CHECK(status({{fact::kAdapterErrors, i(2000)}, {fact::kAdapterDiscards, i(0)}, {fact::kAdapterPackets, i(1'500'000)}, {fact::kAdapterErrorPct, d(0.13)}},
                 L"network.error-counters") == Status::Possible);
    // High share but only 50 errors on an idle adapter.
    CHECK(status({{fact::kAdapterErrors, i(50)}, {fact::kAdapterDiscards, i(0)}, {fact::kAdapterPackets, i(10'000)}, {fact::kAdapterErrorPct, d(0.5)}},
                 L"network.error-counters") == Status::Info);
}

TEST_CASE("network rules: discards are only possible at an extreme share") {
    CHECK(status({{fact::kAdapterErrors, i(0)}, {fact::kAdapterDiscards, i(30'000)}, {fact::kAdapterPackets, i(5'000'000)}, {fact::kAdapterDiscardPct, d(0.6)}},
                 L"network.error-counters") == Status::Info);
    CHECK(status({{fact::kAdapterErrors, i(0)}, {fact::kAdapterDiscards, i(60'000)}, {fact::kAdapterPackets, i(1'000'000)}, {fact::kAdapterDiscardPct, d(5.7)}},
                 L"network.error-counters") == Status::Possible);
}

TEST_CASE("network rules: clean counters and missing counters make no counter finding") {
    CHECK(status({{fact::kAdapterErrors, i(0)}, {fact::kAdapterDiscards, i(0)}, {fact::kAdapterPackets, i(10)}}, L"network.error-counters") == kNone);
    CHECK(status({{fact::kAdapterMedia, t(L"Connected")}}, L"network.error-counters") == kNone);
}

TEST_CASE("network rules: the possible error finding names the counts and shares") {
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kAdapterErrors, i(2000)}, {fact::kAdapterDiscards, i(15)}, {fact::kAdapterPackets, i(1'500'000)},
                            {fact::kAdapterErrorPct, d(0.13)}, {fact::kAdapterDiscardPct, d(0.001)}},
                           L"network.error-counters", keep);
    CHECK(f != nullptr);
    if (!f) return;
    CHECK(f->title == L"Intel I219: 2000 packet errors (0.13%) and 15 discarded packets (under 0.01%) since the adapter started");
    CHECK(f->tags.has(Tag::Maintenance));
    CHECK(!f->evidence.empty());
    CHECK(f->recommendation.find(L"cable") != std::wstring::npos);
}

TEST_CASE("network rules: three resets in the window is a pattern, fewer is information") {
    CHECK(status({{fact::kAdapterResets, i(3)}, {fact::kAdapterLinkLost, i(0)}, {fact::kAdapterEventDays, i(30)}}, L"network.driver-resets") == Status::Possible);
    CHECK(status({{fact::kAdapterResets, i(2)}, {fact::kAdapterLinkLost, i(0)}, {fact::kAdapterEventDays, i(30)}}, L"network.driver-resets") == Status::Info);
    CHECK(status({{fact::kAdapterResets, i(0)}, {fact::kAdapterLinkLost, i(0)}, {fact::kAdapterEventDays, i(30)}}, L"network.driver-resets") == kNone);
}

TEST_CASE("network rules: link losses are counted and never judged") {
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kAdapterResets, i(0)}, {fact::kAdapterLinkLost, i(40)}, {fact::kAdapterEventDays, i(30)}}, L"network.driver-resets", keep);
    CHECK(f && f->status == Status::Info);
    if (!f) return;
    CHECK(f->title == L"Intel I219 lost its link 40 times in the last 30 days");
    CHECK(f->explanation.find(L"unplugged") != std::wstring::npos);
}

TEST_CASE("network rules: Wi-Fi signal is information, an unreadable one says it could not verify") {
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kWifiSignalQuality, i(70)}, {fact::kWifiSignalDbm, d(-65)}, {fact::kWifiRxMbps, d(866.7)}, {fact::kWifiTxMbps, d(433.3)}},
                           L"network.wifi-signal", keep);
    CHECK(f && f->status == Status::Info);
    if (f) CHECK(f->title == L"Intel I219: Wi-Fi signal 70% (about -65 dBm), link rate 866.7 / 433.3 Mbit/s");
    const Finding* u = run({{fact::kWifiSignalQuality, na(L"The WLAN service is not running")}}, L"network.wifi-signal", keep);
    CHECK(u && u->status == Status::Unavailable);
    CHECK(status({{fact::kAdapterKind, t(L"Ethernet")}}, L"network.wifi-signal") == kNone);
}

TEST_CASE("network rules: configuration is described for connected adapters only") {
    std::vector<Finding> keep;
    const Finding* f = run({{fact::kAdapterMedia, t(L"Connected")}, {fact::kAdapterDhcp, b(true)}, {fact::kAdapterDnsLocal, i(1)},
                            {fact::kAdapterDnsPublic, i(1)}, {fact::kAdapterGateway, b(true)}},
                           L"network.config", keep);
    CHECK(f && f->status == Status::Info);
    if (f) CHECK(f->title == L"Intel I219: address from DHCP, 2 DNS servers (1 local, 1 other), default gateway set");
    const Finding* none = run({{fact::kAdapterMedia, t(L"Connected")}, {fact::kAdapterDhcp, b(false)}, {fact::kAdapterDnsLocal, i(0)},
                               {fact::kAdapterDnsPublic, i(0)}, {fact::kAdapterGateway, b(false)}},
                              L"network.config", keep);
    CHECK(none && none->status == Status::Info);
    if (none) CHECK(none->title == L"Intel I219: fixed address, no DNS server, no default gateway");
    CHECK(status({{fact::kAdapterMedia, t(L"Disconnected")}, {fact::kAdapterDnsLocal, i(0)}}, L"network.config") == kNone);
    CHECK(status({{fact::kAdapterMedia, t(L"Connected")}, {fact::kAdapterDnsLocal, na(L"No address entry")}}, L"network.config") == Status::Unavailable);
}

TEST_CASE("network rules: overall is ok only when nothing was flagged and everything was read") {
    {
        const auto fs = evaluateRules(reportOf({summary({{fact::kNetAdapters, i(2)}, {fact::kNetEventCount, i(0)}})}));
        const Finding* f = find(fs, L"network.overall");
        CHECK(f && f->status == Status::Ok);
    }
    {
        const auto fs = evaluateRules(reportOf({summary({{fact::kNetAdapters, i(2)}, {fact::kNetEventCount, i(0)}}),
                                                adapterComponent({{fact::kAdapterResets, i(5)}, {fact::kAdapterLinkLost, i(0)}})}));
        CHECK(find(fs, L"network.driver-resets") && !find(fs, L"network.overall"));
    }
    {
        const auto fs = evaluateRules(reportOf({summary({{fact::kNetAdapters, i(1)}, {fact::kNetEventCount, na(L"The event log API is not available")}})}));
        const Finding* f = find(fs, L"network.overall");
        CHECK(f && f->status == Status::Unavailable);
    }
    {
        const auto fs = evaluateRules(reportOf({summary({{fact::kNetAdapters, i(0)}, {fact::kNetEventCount, i(0)}})}));
        const Finding* f = find(fs, L"network.overall");
        CHECK(f && f->status == Status::Info);
    }
}
