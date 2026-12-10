#include "core/lifetime/power_history.h"

#include <algorithm>

#include "core/text.h"

namespace pchc::lifetime {
namespace {

constexpr wchar_t kKernelGeneral[] = L"Microsoft-Windows-Kernel-General";
constexpr wchar_t kKernelBoot[] = L"Microsoft-Windows-Kernel-Boot";
constexpr wchar_t kKernelPower[] = L"Microsoft-Windows-Kernel-Power";
constexpr wchar_t kTroubleshooter[] = L"Microsoft-Windows-Power-Troubleshooter";
constexpr wchar_t kEventLog[] = L"EventLog";
constexpr wchar_t kUser32[] = L"User32";

std::wstring select(std::wstring_view provider, std::wstring_view ids) {
    return L"*[System[Provider[@Name='" + std::wstring(provider) + L"'] and (" + std::wstring(ids) + L")]]";
}

StartHint bootTypeHint(const events::EventRecord& r) {
    const std::wstring* type = r.get(L"BootType");
    if (!type) return StartHint::ColdBoot;
    const auto v = parseInt64(trim(*type));
    if (!v) return StartHint::ColdBoot;
    switch (*v) {
        case 1: return StartHint::FastStartup;
        case 2: return StartHint::Hibernate;
        default: return StartHint::ColdBoot;
    }
}

// A group of same-kind markers close in time.
struct Group {
    MarkerKind kind;
    std::int64_t first, last;
    bool cold = false, fast = false, hibernate = false;
};

StartKind startKind(const Group& g) {
    if (g.fast) return StartKind::FastStartup;
    if (g.cold) return StartKind::ColdBoot;
    return StartKind::Resume;  // Kernel-Power 107 / Troubleshooter 1 alone, or a hibernation resume.
}

}  // namespace

std::vector<events::EventQuery> powerHistoryQueries() {
    return {
        {L"System", select(kKernelGeneral, L"EventID=12 or EventID=13")},
        {L"System", select(kKernelBoot, L"EventID=27")},
        {L"System", select(kKernelPower, L"EventID=41 or EventID=42 or EventID=107 or EventID=109")},
        {L"System", select(kTroubleshooter, L"EventID=1")},
        {L"System", select(kEventLog, L"EventID=6005 or EventID=6006 or EventID=6008")},
        {L"System", select(kUser32, L"EventID=1074")},
    };
}

std::optional<PowerMarker> classifyPowerEvent(const events::EventRecord& r) {
    const auto marker = [&](MarkerKind k, StartHint h = StartHint::None) { return PowerMarker{r.timeUnixMs, k, h}; };
    const std::wstring& p = r.provider;
    const std::uint32_t id = r.eventId;
    if (equalsNoCase(p, kKernelGeneral)) {
        if (id == 12) return marker(MarkerKind::Start, StartHint::ColdBoot);
        if (id == 13) return marker(MarkerKind::Stop);
    } else if (equalsNoCase(p, kKernelBoot)) {
        if (id == 27) return marker(MarkerKind::Start, bootTypeHint(r));
    } else if (equalsNoCase(p, kKernelPower)) {
        if (id == 107) return marker(MarkerKind::Start);
        if (id == 42 || id == 109) return marker(MarkerKind::Stop);
        if (id == 41) return marker(MarkerKind::Crash);
    } else if (equalsNoCase(p, kTroubleshooter)) {
        if (id == 1) return marker(MarkerKind::Start);
    } else if (equalsNoCase(p, kEventLog)) {
        if (id == 6005) return marker(MarkerKind::Start, StartHint::ColdBoot);
        if (id == 6006) return marker(MarkerKind::Stop);
        if (id == 6008) return marker(MarkerKind::Crash);
    } else if (equalsNoCase(p, kUser32)) {
        if (id == 1074) return marker(MarkerKind::Stop);  // A program or the user asked for shutdown or restart.
    }
    return std::nullopt;
}

std::optional<PowerMarker> sleepStartFromWake(const events::EventRecord& r) {
    if (!equalsNoCase(r.provider, kTroubleshooter) || r.eventId != 1) return std::nullopt;
    const std::wstring* text = r.get(L"SleepTime");
    if (!text) return std::nullopt;
    const auto slept = events::parseIsoUtc(trim(*text));
    // The sleep began before the wake was logged, and not absurdly long before it.
    if (!slept || *slept >= r.timeUnixMs || r.timeUnixMs - *slept > 366LL * 24 * 3'600'000) return std::nullopt;
    return PowerMarker{*slept, MarkerKind::Stop, StartHint::None};
}

void appendPowerMarkers(const events::EventRecord& r, std::vector<PowerMarker>& out) {
    if (const auto m = classifyPowerEvent(r)) out.push_back(*m);
    if (const auto slept = sleepStartFromWake(r)) out.push_back(*slept);
}

namespace {

void bump(std::vector<std::pair<std::wstring, std::size_t>>& counts, const std::wstring& label) {
    for (auto& [name, n] : counts)
        if (name == label) {
            ++n;
            return;
        }
    counts.emplace_back(label, 1);
}

}  // namespace

void tallyPowerEvent(const events::EventRecord& r, std::vector<std::pair<std::wstring, std::size_t>>& counts) {
    std::wstring provider = r.provider;
    constexpr std::wstring_view kPrefix = L"Microsoft-Windows-";
    if (provider.starts_with(kPrefix)) provider.erase(0, kPrefix.size());
    const std::wstring label = provider + L" " + std::to_wstring(r.eventId);
    bump(counts, label);
    if (sleepStartFromWake(r)) bump(counts, label + L" (usable SleepTime)");
}

PowerHistory buildPowerHistory(std::vector<PowerMarker> markers, std::int64_t windowStartUnixMs, std::int64_t nowUnixMs,
                               bool capped) {
    PowerHistory h;
    h.windowStartUnixMs = windowStartUnixMs;
    h.nowUnixMs = nowUnixMs;
    h.capped = capped;
    std::erase_if(markers, [&](const PowerMarker& m) { return m.timeUnixMs < windowStartUnixMs || m.timeUnixMs > nowUnixMs; });
    std::stable_sort(markers.begin(), markers.end(),
                     [](const PowerMarker& a, const PowerMarker& b) { return a.timeUnixMs < b.timeUnixMs; });

    // Crash markers are logged early in the *next* boot, between that boot's own start markers,
    // so they are counted on their own and never split a start group.
    std::int64_t lastCrash = 0;
    for (const PowerMarker& m : markers) {
        if (m.kind != MarkerKind::Crash) continue;
        if (h.crashMarkers == 0 || m.timeUnixMs - lastCrash > kMarkerGroupGapMs) ++h.crashMarkers;
        lastCrash = m.timeUnixMs;
    }
    std::erase_if(markers, [](const PowerMarker& m) { return m.kind == MarkerKind::Crash; });

    std::vector<std::int64_t> unknownGaps;
    std::vector<Group> groups;
    for (const PowerMarker& m : markers) {
        if (groups.empty() || groups.back().kind != m.kind || m.timeUnixMs - groups.back().last > kMarkerGroupGapMs)
            groups.push_back({m.kind, m.timeUnixMs, m.timeUnixMs});
        Group& g = groups.back();
        g.last = m.timeUnixMs;
        g.cold = g.cold || m.hint == StartHint::ColdBoot;
        g.fast = g.fast || m.hint == StartHint::FastStartup;
        g.hibernate = g.hibernate || m.hint == StartHint::Hibernate;
    }

    // Walk the transitions. Until the first marker the state is unknown; a Stop first means the
    // PC was already running when the log begins (the log itself only records while awake).
    enum class State { Unknown, On, Off } state = State::Unknown;
    AwakeSession open;
    const auto close = [&](std::int64_t end, bool ongoing) {
        open.endUnixMs = std::max(end, open.startUnixMs);
        open.ongoing = ongoing;
        h.awakeMs += open.endUnixMs - open.startUnixMs;
        h.sessions.push_back(open);
    };
    for (const Group& g : groups) {
        switch (g.kind) {
            case MarkerKind::Crash: break;  // Removed above.
            case MarkerKind::Start: {
                const StartKind kind = startKind(g);
                if (kind == StartKind::ColdBoot) ++h.coldBoots;
                else if (kind == StartKind::FastStartup) ++h.fastStartupBoots;
                else ++h.resumes;
                if (kind != StartKind::Resume) {
                    h.lastPowerOnUnixMs = g.first;
                    h.lastPowerOnKind = kind;
                }
                if (state == State::On) {  // Started again without a recorded stop.
                    ++h.unknownEnds;
                    if (g.first - open.startUnixMs < kShortSessionMs) ++h.unknownEndsShort;
                    unknownGaps.push_back(g.first - open.startUnixMs);
                }
                open = AwakeSession{g.first, 0, false, false, kind};
                state = State::On;
                break;
            }
            case MarkerKind::Stop:
                if (state == State::On) {
                    close(g.last, false);
                } else if (state == State::Unknown) {
                    open = AwakeSession{windowStartUnixMs, 0, true, false, StartKind::ColdBoot};
                    close(g.last, false);
                } else {
                    ++h.stopsWhileOff;
                }
                state = State::Off;
                break;
        }
    }
    if (state == State::On) close(nowUnixMs, true);
    if (!unknownGaps.empty()) {
        std::sort(unknownGaps.begin(), unknownGaps.end());
        h.unknownEndMedianMs = unknownGaps[unknownGaps.size() / 2];
        for (const std::int64_t gap : unknownGaps) h.unknownEndSpanMs += gap;
    }
    return h;
}

std::int64_t awakeMsSince(const PowerHistory& h, std::int64_t fromUnixMs) {
    std::int64_t total = 0;
    for (const AwakeSession& s : h.sessions) {
        const std::int64_t start = std::max(s.startUnixMs, fromUnixMs);
        if (s.endUnixMs > start) total += s.endUnixMs - start;
    }
    return total;
}

}  // namespace pchc::lifetime
