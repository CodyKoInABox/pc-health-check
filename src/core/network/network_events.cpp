#include "core/network/network_events.h"

#include <algorithm>
#include <map>

#include "core/network/adapter_info.h"
#include "core/text.h"

namespace pchc::network {
namespace {

constexpr const wchar_t* kNdis = L"Microsoft-Windows-NDIS";

std::wstring lower(std::wstring_view s) {
    std::wstring out(s);
    for (wchar_t& c : out)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return out;
}

bool startsWithNoCase(std::wstring_view s, std::wstring_view prefix) {
    return s.size() >= prefix.size() && equalsNoCase(s.substr(0, prefix.size()), prefix);
}

// Intel Ethernet drivers log under their service name: e1dexpress, e1cexpress, e1rexpress, e1iexpress, e1d...
bool isIntelEthernetProvider(std::wstring_view p) {
    return p.size() >= 3 && (p[0] == L'e' || p[0] == L'E') && p[1] == L'1' && ((p[2] >= L'a' && p[2] <= L'z') || (p[2] >= L'A' && p[2] <= L'Z')) &&
           p.size() <= 10;
}

std::wstring driverDisplayName(const std::wstring& provider) {
    if (startsWithNoCase(provider, L"Netwtw")) return L"Intel Wi-Fi driver (" + provider + L")";
    if (isIntelEthernetProvider(provider)) return L"Intel Ethernet driver (" + provider + L")";
    return provider;
}

}  // namespace

std::optional<NetworkEvent> classifyNetworkEvent(const events::EventRecord& r) {
    NetworkEvent e;
    e.provider = r.provider;
    e.timeUnixMs = r.timeUnixMs;
    e.eventId = r.eventId;
    if (equalsNoCase(r.provider, kNdis)) {
        if (r.eventId != 10400) return std::nullopt;
        e.kind = NetworkEventKind::DriverReset;
        if (const std::wstring* g = r.get(L"IfGuid")) e.adapterGuid = normalizeGuid(*g);
        if (const std::wstring* n = r.get(L"AdapterName")) e.adapterName = std::wstring(trim(*n));
        if (e.adapterGuid.empty() && e.adapterName.empty()) return std::nullopt;  // Cannot say which adapter.
        return e;
    }
    if (startsWithNoCase(r.provider, L"Netwtw") && r.eventId == 5002) {
        e.kind = NetworkEventKind::DriverReset;
        return e;
    }
    if (isIntelEthernetProvider(r.provider) && r.eventId == 27) {
        e.kind = NetworkEventKind::LinkLost;
        return e;
    }
    return std::nullopt;
}

std::wstring networkEventQuery(int days) {
    return L"*[System[TimeCreated[timediff(@SystemTime) <= " + std::to_wstring(static_cast<std::int64_t>(days) * 86'400'000) +
           L"] and ((Provider[@Name='Microsoft-Windows-NDIS'] and EventID=10400) or EventID=5002 or EventID=27)]]";
}

std::vector<NetworkEventGroup> groupNetworkEvents(const std::vector<NetworkEvent>& events, std::int64_t nowMs, int days) {
    const std::int64_t since = nowMs - static_cast<std::int64_t>(days) * 86'400'000;
    std::map<std::wstring, NetworkEventGroup> groups;
    for (const NetworkEvent& e : events) {
        if (e.timeUnixMs < since) continue;
        const bool ndis = !e.adapterGuid.empty() || !e.adapterName.empty();
        const std::wstring key = ndis ? (!e.adapterGuid.empty() ? e.adapterGuid : lower(e.adapterName)) : lower(e.provider);
        NetworkEventGroup& g = groups[key];
        g.key = key;
        if (g.name.empty() || !g.lastSeen || e.timeUnixMs >= *g.lastSeen) {
            g.name = ndis ? (e.adapterName.empty() ? e.adapterGuid : e.adapterName) : driverDisplayName(e.provider);
            if (ndis) {
                if (!e.adapterGuid.empty()) g.adapterGuid = e.adapterGuid;
                if (!e.adapterName.empty()) g.adapterName = e.adapterName;
            }
        }
        (e.kind == NetworkEventKind::DriverReset ? g.resets : g.linkLost) += 1;
        if (!g.firstSeen || e.timeUnixMs < *g.firstSeen) g.firstSeen = e.timeUnixMs;
        if (!g.lastSeen || e.timeUnixMs > *g.lastSeen) g.lastSeen = e.timeUnixMs;
    }
    std::vector<NetworkEventGroup> out;
    out.reserve(groups.size());
    for (auto& [key, g] : groups) out.push_back(std::move(g));
    std::sort(out.begin(), out.end(), [](const NetworkEventGroup& a, const NetworkEventGroup& b) {
        if (a.total() != b.total()) return a.total() > b.total();
        return lower(a.name) < lower(b.name);
    });
    return out;
}

}  // namespace pchc::network
