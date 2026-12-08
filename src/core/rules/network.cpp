#include "core/rules/network.h"

#include <cstdio>

#include "core/network/network_report.h"
#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

constexpr Category Cfg = Category::Configuration;
constexpr Category Stab = Category::Stability;
constexpr Category Perf = Category::Performance;

constexpr RuleInfo kRules[] = {
    {L"network.error-counters", Stab, L"Packet errors and discards on a network adapter",
     L"adapter.errors, adapter.discards, adapter.packets, adapter.error_pct, adapter.discard_pct",
     L">= 100 errors and >= 0.1% of packets in error = possible; >= 1,000 discards and >= 5% of packets = possible; any "
     L"smaller count = information",
     L"GetIfTable2 (InErrors, OutErrors, InDiscards, OutDiscards); IEEE 802.3 clause 40.1.1 (bit error ratio 1e-10); the "
     L"percentages are heuristic"},
    {L"network.driver-resets", Stab, L"Network adapters that keep resetting",
     L"adapter.driver_resets, adapter.link_lost, adapter.event_days",
     L">= 3 resets (NDIS 10400, Intel Wi-Fi 5002) of one adapter or driver in 30 days = possible; fewer = information; link "
     L"losses are only counted, because unplugging a cable logs them too",
     L"Heuristic; System log (Microsoft-Windows-NDIS, Intel Netwtw and e1d drivers)"},
    {L"network.wifi-signal", Perf, L"Wi-Fi signal and link rate",
     L"wifi.signal_quality, wifi.signal_dbm, wifi.rx_mbps, wifi.tx_mbps",
     L"Information only: one reading is not a diagnosis; quality 0-100 maps linearly to -100..-50 dBm",
     L"Native Wifi API (WlanQueryInterface, wlan_intf_opcode_current_connection); WLAN_SIGNAL_QUALITY documentation"},
    {L"network.config", Cfg, L"IP configuration of connected adapters",
     L"adapter.dhcp, adapter.dns_local, adapter.dns_public, adapter.gateway",
     L"Information only: DHCP or fixed address, number of DNS servers (local and other), default gateway",
     L"GetAdaptersAddresses"},
    {L"network.overall", Cfg, L"Network adapters without problems",
     L"network.adapters, network.events_recent",
     L"Nothing above flagged = ok; no physical adapter = information; unreadable adapters or System log = could not verify",
     L"GetIfTable2; System event log"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

std::wstring countText(double n, const wchar_t* one, const wchar_t* many) { return num(n) + L" " + (n == 1 ? one : many); }

std::wstring pct(double v) {
    if (v > 0 && v < 0.01) return L"under 0.01%";
    wchar_t buf[32];
    std::swprintf(buf, 32, v < 10 ? L"%.2f%%" : L"%.1f%%", v);
    return buf;
}

void errorCounters(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto errors = f.number(fact::kAdapterErrors);
    const auto discards = f.number(fact::kAdapterDiscards);
    if (!errors.present() || !discards.present()) return;
    if (errors.value <= 0 && discards.value <= 0) return;
    const auto packets = f.number(fact::kAdapterPackets);
    const auto errorPct = f.number(fact::kAdapterErrorPct);
    const auto discardPct = f.number(fact::kAdapterDiscardPct);
    const bool badErrors = errorPct.present() && errors.value >= threshold::kAdapterErrorMinCount && errorPct.value >= threshold::kAdapterErrorPct;
    const bool badDiscards =
        discardPct.present() && discards.value >= threshold::kAdapterDiscardMinCount && discardPct.value >= threshold::kAdapterDiscardPct;

    std::wstring what;
    if (errors.value > 0) {
        what += countText(errors.value, L"packet error", L"packet errors");
        if (errorPct.present()) what += L" (" + pct(errorPct.value) + L")";
    }
    if (discards.value > 0) {
        if (!what.empty()) what += L" and ";
        what += countText(discards.value, L"discarded packet", L"discarded packets");
        if (discardPct.present()) what += L" (" + pct(discardPct.value) + L")";
    }
    FindingParts p;
    p.evidence = evidenceFrom({errors.property, discards.property, packets.property, errorPct.property, discardPct.property});
    p.title = c.name + L": " + what + L" since the adapter started";
    if (badErrors || badDiscards) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Maintenance};
        if (badErrors) {
            p.explanation = L"A healthy wired link loses almost no packets to errors (the Ethernet standard's objective is about one "
                            L"bad bit in ten billion). This share is much higher, which usually means a worn or poorly crimped cable, "
                            L"a dirty or damaged port, a duplex mismatch, or a failing adapter or switch port. On Wi-Fi it can also be "
                            L"interference or a weak signal.";
            p.recommendation = L"Try another cable and another switch or router port; check that speed and duplex are on automatic "
                               L"on both ends. For Wi-Fi, move closer or change the channel and update the adapter driver.";
        } else {
            p.explanation = L"A large share of packets was dropped by the adapter or Windows. A few discards are normal (unwanted "
                            L"broadcast traffic, a protocol that is not bound), but this share is unusual and can mean the adapter "
                            L"or its driver cannot keep up, or a filter driver is dropping traffic.";
            p.recommendation = L"Update the adapter driver, and check for security or VPN software that filters traffic.";
        }
    } else {
        p.status = Status::Info;
        p.explanation = L"Counters are cumulative since the adapter started. Small numbers like this are normal and are shown for "
                        L"information; they are only reported as a possible problem when they are a large share of the traffic.";
    }
    out.push_back(makeFinding(rule(L"network.error-counters"), c, std::move(p)));
}

void driverResets(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto resets = f.number(fact::kAdapterResets);
    const auto linkLost = f.number(fact::kAdapterLinkLost);
    if (!resets.present()) return;
    const double nLinks = linkLost.present() ? linkLost.value : 0;
    if (resets.value <= 0 && nLinks <= 0) return;
    const auto days = f.number(fact::kAdapterEventDays);
    const std::wstring window = days.present() ? L" in the last " + num(days.value) + L" days" : L"";
    FindingParts p;
    p.evidence = evidenceFrom({resets.property, linkLost.property, days.property});
    if (resets.value > 0) {
        p.title = c.name + L" was reset " + countText(resets.value, L"time", L"times") + window;
    } else {
        p.title = c.name + L" lost its link " + countText(nLinks, L"time", L"times") + window;
    }
    if (resets.value >= threshold::kAdapterResetsRepeated) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Maintenance};
        p.explanation = L"Windows or the driver reset the adapter repeatedly, which drops the connection each time. Repeated resets "
                        L"usually come from a faulty driver, power-saving settings that switch the adapter off, or failing hardware or "
                        L"cabling.";
        p.recommendation = L"Install the adapter maker's latest driver, turn off \"Allow the computer to turn off this device to save "
                           L"power\" in the adapter's Power Management tab, and try another cable or port.";
    } else {
        p.status = Status::Info;
        p.explanation = resets.value > 0 ? L"One or two resets can follow a driver update, sleep or a cable being moved; it is only "
                                           L"reported as a possible problem when it repeats."
                                         : L"The Intel Ethernet driver logs this whenever the cable is unplugged or the other end turns off, "
                                           L"so it is counted here for information and never judged.";
        if (resets.value > 0 && nLinks > 0) p.explanation += L" The driver also logged " + countText(nLinks, L"link loss", L"link losses") + L".";
    }
    out.push_back(makeFinding(rule(L"network.driver-resets"), c, std::move(p)));
}

void wifiSignal(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto quality = f.number(fact::kWifiSignalQuality);
    if (quality.unavailable()) {
        noteUnavailable(quality, rule(L"network.wifi-signal"), c, L"The Wi-Fi signal and link rate", out);
        return;
    }
    if (!quality.present()) return;
    const auto dbm = f.number(fact::kWifiSignalDbm);
    const auto rx = f.number(fact::kWifiRxMbps);
    const auto tx = f.number(fact::kWifiTxMbps);
    FindingParts p;
    p.status = Status::Info;
    p.evidence = evidenceFrom({quality.property, dbm.property, rx.property, tx.property});
    p.title = c.name + L": Wi-Fi signal " + num(quality.value) + L"%";
    if (dbm.present()) p.title += L" (about " + num(dbm.value) + L" dBm)";
    if (rx.present() && tx.present()) p.title += L", link rate " + num(rx.value) + L" / " + num(tx.value) + L" Mbit/s";
    p.explanation = L"A single reading taken during the check-up, shown for information. Signal quality changes with distance and "
                    L"interference, and the link rate shown is what the adapter negotiated, not the internet speed. Windows reports "
                    L"quality from 0 to 100, which maps to about -100 to -50 dBm.";
    out.push_back(makeFinding(rule(L"network.wifi-signal"), c, std::move(p)));
}

void config(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto media = f.text(fact::kAdapterMedia);
    if (!media.present() || media.value != L"Connected") return;
    const auto local = f.number(fact::kAdapterDnsLocal);
    if (local.unavailable()) {
        noteUnavailable(local, rule(L"network.config"), c, L"The IP configuration", out);
        return;
    }
    if (!local.present()) return;
    const auto pub = f.number(fact::kAdapterDnsPublic);
    const auto dhcp = f.flag(fact::kAdapterDhcp);
    const auto gateway = f.flag(fact::kAdapterGateway);
    FindingParts p;
    p.status = Status::Info;
    p.evidence = evidenceFrom({dhcp.property, local.property, pub.property, gateway.property});
    std::wstring dns;
    const double total = local.value + (pub.present() ? pub.value : 0);
    if (total == 0) {
        dns = L"no DNS server";
    } else {
        dns = countText(total, L"DNS server", L"DNS servers");
        if (pub.present() && local.value > 0 && pub.value > 0)
            dns += L" (" + num(local.value) + L" local, " + num(pub.value) + L" other)";
        else if (pub.present() && pub.value > 0)
            dns += L", not on the local network";
        else
            dns += L" on the local network";
    }
    p.title = c.name + L": " + (dhcp.present() ? (dhcp.value ? L"address from DHCP" : L"fixed address") : L"address source unknown") + L", " + dns +
              (gateway.present() ? (gateway.value ? L", default gateway set" : L", no default gateway") : L"");
    p.explanation = L"Shown for information. Nothing here is a fault by itself: a fixed address or a public DNS server is a normal "
                    L"choice, and no gateway just means this network has no route out. No internet test is made.";
    out.push_back(makeFinding(rule(L"network.config"), c, std::move(p)));
}

void overall(const Component& c, const Facts& f, bool anyProblem, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"network.overall");
    const auto adapters = f.number(fact::kNetAdapters);
    const auto events = f.number(fact::kNetEventCount);
    noteUnavailable(adapters, r, c, L"The list of network adapters", out);
    noteUnavailable(events, r, c, L"Network driver events in the System log", out);
    if (adapters.present() && adapters.value == 0) {
        FindingParts p;
        p.status = Status::Info;
        p.evidence = evidenceFrom({adapters.property});
        p.title = L"No physical network adapter was found";
        p.explanation = L"Virtual and filter adapters are not checked. This PC has no network card Windows reports as physical.";
        out.push_back(makeFinding(r, c, std::move(p)));
    } else if (adapters.present() && events.present() && !anyProblem) {
        FindingParts p;
        p.status = Status::Ok;
        p.evidence = evidenceFrom({adapters.property, events.property});
        p.title = L"No network adapter problems found (" + countText(adapters.value, L"adapter", L"adapters") + L" checked)";
        p.explanation = L"No adapter has a large share of packet errors or discards, and no adapter or network driver was reset "
                        L"repeatedly in the last 30 days.";
        out.push_back(makeFinding(r, c, std::move(p)));
    }
}

}  // namespace

std::span<const RuleInfo> networkRules() { return kRules; }

void evaluateNetwork(const Report& report, std::vector<Finding>& out) {
    const std::size_t before = out.size();
    const Component* summary = nullptr;
    for (const Component& c : report.components) {
        if (!std::wstring_view(c.id).starts_with(network::kNetworkIdPrefix)) continue;
        if (c.id == L"network/summary") {
            summary = &c;
            continue;
        }
        const Facts f(c);
        errorCounters(c, f, out);
        driverResets(c, f, out);
        wifiSignal(c, f, out);
        config(c, f, out);
    }
    bool anyProblem = false;
    for (std::size_t i = before; i < out.size(); ++i) anyProblem = anyProblem || severityRank(out[i].status) >= 2;
    if (summary) overall(*summary, Facts(*summary), anyProblem, out);
}

}  // namespace pchc::rules
