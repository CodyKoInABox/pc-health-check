#include "core/events/aggregate.h"

#include <algorithm>
#include <map>

namespace pchc::events {
namespace {

std::int64_t distance(std::int64_t a, std::int64_t b) { return a > b ? a - b : b - a; }

std::wstring label(const ClassifiedEvent& e) { return e.provider + L" " + std::to_wstring(e.eventId); }

// Index of the nearest incident in range accepted by `ok`, or -1.
template <class Pred>
std::ptrdiff_t nearest(const std::vector<Incident>& v, std::int64_t t, Pred ok) {
    std::ptrdiff_t best = -1;
    std::int64_t bestDistance = kSameIncidentMs + 1;
    for (std::size_t i = 0; i < v.size(); ++i) {
        const std::int64_t d = distance(v[i].event.timeUnixMs, t);
        if (d < bestDistance && ok(v[i])) {
            best = static_cast<std::ptrdiff_t>(i);
            bestDistance = d;
        }
    }
    return best;
}

bool has(const Incident& i, Origin o) {
    if (i.event.origin == o) return true;
    const wchar_t* name = o == Origin::KernelPower41 ? L"Kernel-Power 41" : L"EventLog 6008";
    return std::find_if(i.alsoLogged.begin(), i.alsoLogged.end(),
                        [&](const std::wstring& s) { return s.find(name) != std::wstring::npos; }) != i.alsoLogged.end();
}

}  // namespace

Aggregate aggregate(std::vector<ClassifiedEvent> events, std::int64_t nowMs, int recentDays, int totalDays) {
    const std::int64_t totalFrom = nowMs - std::int64_t{totalDays} * kDayMs;
    const std::int64_t recentFrom = nowMs - std::int64_t{recentDays} * kDayMs;
    std::erase_if(events, [&](const ClassifiedEvent& e) { return e.timeUnixMs < totalFrom; });
    std::stable_sort(events.begin(), events.end(),
                     [](const ClassifiedEvent& a, const ClassifiedEvent& b) { return a.timeUnixMs < b.timeUnixMs; });

    Aggregate out;
    std::vector<Incident>& crashes = out.incidents;  // Reboot-related first; others appended below.
    for (const ClassifiedEvent& e : events)
        if (e.origin == Origin::BugCheck1001) crashes.push_back({e, {}});
    for (const ClassifiedEvent& e : events) {
        if (e.origin != Origin::KernelPower41) continue;
        const auto at = nearest(crashes, e.timeUnixMs, [](const Incident& i) {
            return i.event.origin == Origin::BugCheck1001 && !has(i, Origin::KernelPower41);
        });
        if (at < 0) {
            crashes.push_back({e, {}});
            continue;
        }
        Incident& i = crashes[static_cast<std::size_t>(at)];
        if (!i.event.bugcheckCode && e.bugcheckCode) {
            i.event.bugcheckCode = e.bugcheckCode;
            i.event.detail = e.detail;
        }
        i.alsoLogged.push_back(label(e));
    }
    for (const ClassifiedEvent& e : events) {
        if (e.origin != Origin::EventLog6008) continue;
        const auto at = nearest(crashes, e.timeUnixMs, [](const Incident& i) {
            return i.event.origin != Origin::EventLog6008 && !has(i, Origin::EventLog6008);
        });
        if (at < 0) crashes.push_back({e, {}});
        else crashes[static_cast<std::size_t>(at)].alsoLogged.push_back(label(e));
    }
    for (const ClassifiedEvent& e : events)
        if (e.origin == Origin::Other) out.incidents.push_back({e, {}});

    std::stable_sort(out.incidents.begin(), out.incidents.end(),
                     [](const Incident& a, const Incident& b) { return a.event.timeUnixMs > b.event.timeUnixMs; });

    std::map<std::uint32_t, int> codes;
    for (const Incident& i : out.incidents) {
        SignalStats& s = out.stats[static_cast<std::size_t>(i.event.signal)];
        const std::int64_t t = i.event.timeUnixMs;
        ++s.total;
        if (t >= recentFrom) ++s.recent;
        if (!s.firstSeen || t < *s.firstSeen) s.firstSeen = t;
        if (!s.lastSeen || t > *s.lastSeen) s.lastSeen = t;
        if (i.event.signal == Signal::BugCheck && i.event.bugcheckCode) ++codes[*i.event.bugcheckCode];
    }
    for (const auto& [code, n] : codes) out.bugcheckCodes.push_back(code);
    std::stable_sort(out.bugcheckCodes.begin(), out.bugcheckCodes.end(),
                     [&](std::uint32_t a, std::uint32_t b) { return codes[a] > codes[b]; });
    return out;
}

}  // namespace pchc::events
