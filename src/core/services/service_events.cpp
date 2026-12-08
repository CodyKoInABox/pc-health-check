#include "core/services/service_events.h"

#include <algorithm>
#include <map>

#include "core/text.h"

namespace pchc::services {
namespace {

constexpr const wchar_t* kProvider = L"Service Control Manager";

std::wstring lower(std::wstring s) {
    for (wchar_t& c : s)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return s;
}

}  // namespace

std::optional<ServiceEvent> classifyServiceEvent(const events::EventRecord& r) {
    if (!equalsNoCase(r.provider, kProvider)) return std::nullopt;
    ServiceEventKind kind;
    const wchar_t* nameParam = L"param1";
    switch (r.eventId) {
        case 7031:
        case 7034: kind = ServiceEventKind::Crash; break;
        case 7000:
        case 7023: kind = ServiceEventKind::StartFailure; break;
        case 7009:
            kind = ServiceEventKind::StartFailure;
            nameParam = L"param2";
            break;
        default: return std::nullopt;
    }
    const std::wstring* name = r.get(nameParam);
    if (!name) return std::nullopt;
    const std::wstring_view trimmed = trim(*name);
    if (trimmed.empty()) return std::nullopt;
    return ServiceEvent{kind, std::wstring(trimmed), r.timeUnixMs, r.eventId};
}

std::wstring serviceEventQuery(int days) {
    return L"*[System[TimeCreated[timediff(@SystemTime) <= " + std::to_wstring(static_cast<std::int64_t>(days) * 86'400'000) +
           L"] and Provider[@Name='Service Control Manager'] and (EventID=7000 or EventID=7009 or EventID=7023 or "
           L"EventID=7031 or EventID=7034)]]";
}

std::vector<ServiceEventGroup> groupServiceEvents(const std::vector<ServiceEvent>& events, std::int64_t nowMs, int days) {
    const std::int64_t since = nowMs - static_cast<std::int64_t>(days) * 86'400'000;
    std::map<std::wstring, ServiceEventGroup> groups;
    for (const ServiceEvent& e : events) {
        if (e.timeUnixMs < since) continue;
        ServiceEventGroup& g = groups[lower(e.name)];
        if (!g.lastSeen || e.timeUnixMs >= *g.lastSeen) g.name = e.name;
        (e.kind == ServiceEventKind::Crash ? g.crashes : g.startFailures) += 1;
        if (!g.firstSeen || e.timeUnixMs < *g.firstSeen) g.firstSeen = e.timeUnixMs;
        if (!g.lastSeen || e.timeUnixMs > *g.lastSeen) g.lastSeen = e.timeUnixMs;
    }
    std::vector<ServiceEventGroup> out;
    out.reserve(groups.size());
    for (auto& [key, g] : groups) out.push_back(std::move(g));
    std::sort(out.begin(), out.end(), [](const ServiceEventGroup& a, const ServiceEventGroup& b) {
        if (a.total() != b.total()) return a.total() > b.total();
        return lower(a.name) < lower(b.name);
    });
    return out;
}

}  // namespace pchc::services
