#include "core/lifetime/lifetime_report.h"

#include <algorithm>
#include <cmath>

#include "core/format.h"
#include "core/lifetime/edid.h"
#include "core/text.h"

namespace pchc::lifetime {
namespace {

constexpr wchar_t kTick[] = L"GetTickCount64";
constexpr wchar_t kUnbiased[] = L"QueryUnbiasedInterruptTime";
constexpr wchar_t kHiberboot[] = L"HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Power\\HiberbootEnabled";
constexpr wchar_t kLog[] = L"System event log (Kernel-General 12/13, Kernel-Boot 27, Kernel-Power 41/42/107/109, EventLog 6005/6006/6008, User32 1074)";
constexpr wchar_t kFirstInstall[] = L"Device property DEVPKEY_Device_FirstInstallDate";
constexpr wchar_t kLastArrival[] = L"Device property DEVPKEY_Device_LastArrivalDate";
constexpr wchar_t kEdid[] = L"Monitor EDID (Device Parameters\\EDID)";
constexpr wchar_t kEstimate[] = L"Estimate: Windows awake time (System event log) since the device was installed";

Property prop(std::wstring key, Value v, std::wstring source, std::wstring unit = L"") {
    return Property{std::move(key), std::move(v), std::move(unit), std::move(source)};
}

template <class T>
Value valueOf(const Result<T>& r) {
    if (!r) return Unavailable{r.error()};
    return Value(r.value());
}

Value dateOf(const Result<std::int64_t>& r) {
    if (!r) return Unavailable{r.error()};
    return Value(formatUtcDate(*r));
}

std::wstring hoursText(std::int64_t ms) { return formatDecimal(hoursOf(ms), 1) + L" h"; }

std::wstring_view kindText(StartKind k) {
    switch (k) {
        case StartKind::ColdBoot: return L"Full start (cold boot or restart)";
        case StartKind::FastStartup: return L"Fast Startup (resumed from a hybrid shutdown)";
        case StartKind::Resume: return L"Resume from sleep or hibernation";
    }
    return L"";
}

Finding finding(std::wstring id, Status s, std::wstring subject, std::wstring title, std::wstring why,
                std::vector<Evidence> evidence, std::wstring todo = L"") {
    Finding f;
    f.ruleId = std::move(id);
    f.category = Category::System;
    f.status = s;
    f.subject = std::move(subject);
    f.title = std::move(title);
    f.explanation = std::move(why);
    f.recommendation = std::move(todo);
    f.evidence = std::move(evidence);
    return f;
}

void addUptime(const LifetimeInputs& in, LifetimeOutput& out) {
    Component c{kUptimeId, Category::System, L"Uptime", {}};
    auto& p = c.properties;
    if (in.uptimeMs) {
        p.push_back(prop(L"lifetime.uptime_h", hoursOf(*in.uptimeMs), kTick, L"h"));
        p.push_back(prop(L"lifetime.kernel_started", formatUtc(in.nowUnixMs - *in.uptimeMs), kTick));
    } else {
        p.push_back(prop(L"lifetime.uptime_h", Unavailable{in.uptimeMs.error()}, kTick, L"h"));
    }
    p.push_back(in.awakeSinceStartMs ? prop(L"lifetime.awake_since_start_h", hoursOf(*in.awakeSinceStartMs), kUnbiased, L"h")
                                     : prop(L"lifetime.awake_since_start_h", Unavailable{in.awakeSinceStartMs.error()}, kUnbiased, L"h"));
    p.push_back(prop(L"lifetime.fast_startup", valueOf(in.fastStartup), kHiberboot));
    if (!in.history) {
        p.push_back(prop(L"lifetime.last_power_on", Unavailable{in.history.error()}, kLog));
    } else if (!in.history->lastPowerOnUnixMs) {
        p.push_back(prop(L"lifetime.last_power_on", Unavailable{L"No start of Windows is recorded in the System log"}, kLog));
    } else {
        const PowerHistory& h = *in.history;
        p.push_back(prop(L"lifetime.last_power_on", formatUtc(*h.lastPowerOnUnixMs), kLog));
        p.push_back(prop(L"lifetime.last_power_on_kind", std::wstring(kindText(*h.lastPowerOnKind)), kLog));
        p.push_back(prop(L"lifetime.awake_since_power_on_h", hoursOf(awakeMsSince(h, *h.lastPowerOnUnixMs)), kLog, L"h"));
    }
    out.components.push_back(std::move(c));

    // Fast Startup makes "uptime" count from an older start than the last time the PC was switched on.
    if (in.fastStartup && *in.fastStartup && in.uptimeMs && in.history && in.history->lastPowerOnUnixMs) {
        const std::int64_t kernelStart = in.nowUnixMs - *in.uptimeMs;
        const std::int64_t powerOn = *in.history->lastPowerOnUnixMs;
        if (powerOn - kernelStart > 10 * 60 * 1000) {
            out.findings.push_back(finding(
                L"lifetime.fast-startup-uptime", Status::Info, L"Uptime",
                L"Uptime counts from " + formatUtc(kernelStart) + L", but the PC was last switched on " + formatUtc(powerOn),
                L"Fast Startup is on, so Shut down hibernates the Windows kernel instead of closing it, and the uptime "
                L"counter carries on across shutdowns. The Task Manager uptime therefore does not mean the PC was left on. "
                L"The time since the last power-on comes from the System event log.",
                {{kHiberboot, L"HiberbootEnabled = 1"},
                 {kTick, L"kernel running " + formatDuration(*in.uptimeMs / 1000)},
                 {kLog, L"last start " + formatUtc(powerOn) + L" (" + std::wstring(kindText(*in.history->lastPowerOnKind)) + L")"}},
                L"Use Restart (not Shut down) when you want a completely fresh start of Windows."));
        }
    }
}

void addHistory(const LifetimeInputs& in, LifetimeOutput& out) {
    Component c{kHistoryId, Category::System, L"Power-on history (System event log)", {}};
    auto& p = c.properties;
    if (!in.history) {
        p.push_back(prop(L"lifetime.awake_h", Unavailable{in.history.error()}, kLog, L"h"));
        out.components.push_back(std::move(c));
        out.findings.push_back(finding(L"lifetime.history", Status::Unavailable, L"Power-on history",
                                       L"The power-on history could not be read", in.history.error(), {{kLog, in.history.error()}}));
        return;
    }
    const PowerHistory& h = *in.history;
    const double days = static_cast<double>(h.nowUnixMs - h.windowStartUnixMs) / 86'400'000.0;
    p.push_back(prop(L"lifetime.log_since", formatUtc(h.windowStartUnixMs), kLog));
    p.push_back(prop(L"lifetime.log_days", std::round(days * 10) / 10, kLog, L"days"));
    p.push_back(prop(L"lifetime.awake_h", hoursOf(h.awakeMs), kLog, L"h"));
    if (days >= 1) p.push_back(prop(L"lifetime.awake_per_day_h", std::round(hoursOf(h.awakeMs) / days * 10) / 10, kLog, L"h"));
    p.push_back(prop(L"lifetime.boots", static_cast<std::int64_t>(h.boots()), kLog));
    p.push_back(prop(L"lifetime.cold_boots", static_cast<std::int64_t>(h.coldBoots), kLog));
    p.push_back(prop(L"lifetime.fast_boots", static_cast<std::int64_t>(h.fastStartupBoots), kLog));
    p.push_back(prop(L"lifetime.resumes", static_cast<std::int64_t>(h.resumes), kLog));
    p.push_back(prop(L"lifetime.unknown_end_sessions", static_cast<std::int64_t>(h.unknownEnds), kLog));
    if (h.unknownEnds > 0) {
        p.push_back(prop(L"lifetime.unknown_end_short", static_cast<std::int64_t>(h.unknownEndsShort), kLog));
        p.push_back(prop(L"lifetime.unknown_end_median_h", hoursOf(h.unknownEndMedianMs), kLog, L"h"));
        p.push_back(prop(L"lifetime.unknown_end_span_h", hoursOf(h.unknownEndSpanMs), kLog, L"h"));
    }
    p.push_back(prop(L"lifetime.stops_while_off", static_cast<std::int64_t>(h.stopsWhileOff), kLog));
    if (!h.eventCounts.empty()) {
        std::wstring counts;
        for (const auto& [label, n] : h.eventCounts) counts += (counts.empty() ? L"" : L"; ") + label + L": " + std::to_wstring(n);
        p.push_back(prop(L"lifetime.event_counts", counts, kLog));
    }
    p.push_back(prop(L"lifetime.unexpected_shutdowns", static_cast<std::int64_t>(h.crashMarkers), kLog));
    if (h.capped) p.push_back(prop(L"lifetime.log_capped", true, kLog));
    out.components.push_back(std::move(c));

    if (h.sessions.empty() && h.boots() == 0 && h.resumes == 0) {
        out.findings.push_back(finding(L"lifetime.history", Status::Unavailable, L"Power-on history",
                                       L"The System log records no starts or shutdowns",
                                       L"The System event log since " + formatUtc(h.windowStartUnixMs) +
                                           L" has none of the start, sleep or shutdown events the history is built from.",
                                       {{kLog, L"0 markers"}}));
        return;
    }
    std::wstring why = L"Counted from the start, sleep and shutdown events in the System event log, which only goes back to " +
                       formatUtcDate(h.windowStartUnixMs) +
                       L" on this PC. Time asleep, hibernated or switched off is not counted.";
    if (h.unknownEnds > 0) {
        why += L" " + std::to_wstring(h.unknownEnds);
        if (h.unknownEnds <= h.crashMarkers) {
            why += L" session(s) ended without a recorded shutdown (crash, reset or power loss)";
        } else {
            // Most are not crashes Windows logged: do not call them that.
            why += L" session(s) have no recorded end: a start follows another start with no logged sleep or shutdown in between. "
                   L"Only " + std::to_wstring(h.crashMarkers) + L" unexpected shutdown(s) (crash, reset or power loss) were logged";
            if (h.unknownEndsShort > 0)
                why += L", and " + std::to_wstring(h.unknownEndsShort) + L" of the sessions lasted under 10 minutes before the next start";
        }
        why += L"; their time is left out, so the total is a minimum.";
    }
    if (h.capped) why += L" The log had more events than were read, so only the most recent part was used.";
    out.findings.push_back(finding(
        L"lifetime.history", Status::Info, L"Power-on history",
        L"Awake at least " + hoursText(h.awakeMs) + L" in the last " + formatDecimal(days, 0) + L" days (" +
            std::to_wstring(h.boots()) + L" starts, " + std::to_wstring(h.resumes) + L" resumes)",
        why,
        {{kLog, std::to_wstring(h.coldBoots) + L" full starts, " + std::to_wstring(h.fastStartupBoots) + L" Fast Startup starts, " +
                    std::to_wstring(h.resumes) + L" resumes, " + std::to_wstring(h.sessions.size()) + L" timed sessions since " +
                    formatUtc(h.windowStartUnixMs)}}));
    if (!h.eventCounts.empty()) {
        std::wstring counts;
        for (const auto& [label, n] : h.eventCounts) counts += (counts.empty() ? L"" : L"; ") + label + L": " + std::to_wstring(n);
        out.findings.back().evidence.push_back({kLog, L"events read: " + counts});
    }
}

void addGpus(const LifetimeInputs& in, LifetimeOutput& out) {
    if (!in.gpus) {
        Component c{std::wstring(kGpuIdPrefix) + L"0", Category::Graphics, L"Graphics card", {}};
        c.properties.push_back(prop(L"lifetime.device_first_installed", Unavailable{in.gpus.error()}, kFirstInstall));
        out.components.push_back(std::move(c));
        return;
    }
    // Drivers that add a display of their own (VR headsets, remote desktop, virtual monitors) sit on
    // the ROOT or software bus. They are not graphics hardware, so when a real PCI adapter is there
    // they are left out instead of getting their own on-time estimate.
    const bool havePci = std::any_of(in.gpus->begin(), in.gpus->end(), [](const DeviceDates& d) {
        return equalsNoCase(d.bus, L"PCI") && !isSoftwareDisplayDevice(d.description);
    });
    std::size_t n = 0;
    for (const DeviceDates& d : *in.gpus) {
        if (isSoftwareDisplayDevice(d.description)) continue;
        if (havePci && !equalsNoCase(d.bus, L"PCI")) continue;
        const std::wstring name = d.description.empty() ? L"Graphics adapter " + std::to_wstring(n + 1) : d.description;
        Component c{std::wstring(kGpuIdPrefix) + std::to_wstring(n++), Category::Graphics, name, {}};
        auto& p = c.properties;
        p.push_back(prop(L"lifetime.device_first_installed", dateOf(d.firstInstallUnixMs), kFirstInstall));
        p.push_back(prop(L"lifetime.device_last_connected", dateOf(d.lastArrivalUnixMs), kLastArrival));
        if (!in.history) {
            p.push_back(prop(L"lifetime.gpu_on_hours_estimate", Unavailable{L"No power-on history: " + in.history.error()}, kEstimate, L"h"));
        } else if (!d.firstInstallUnixMs) {
            p.push_back(prop(L"lifetime.gpu_on_hours_estimate",
                             Unavailable{L"The card's install date is unknown, so its share of the history cannot be told"},
                             kEstimate, L"h"));
        } else {
            const PowerHistory& h = *in.history;
            const std::int64_t from = std::max(*d.firstInstallUnixMs, h.windowStartUnixMs);
            p.push_back(prop(L"lifetime.gpu_on_hours_estimate", hoursOf(awakeMsSince(h, from)), kEstimate, L"h"));
            p.push_back(prop(L"lifetime.estimate_from", formatUtcDate(from), kEstimate));
            p.push_back(prop(L"lifetime.estimate_note",
                             *d.firstInstallUnixMs >= h.windowStartUnixMs
                                 ? std::wstring(L"Covers the whole time since the card was installed (a minimum: sessions that "
                                                L"ended in a crash are not counted)")
                                 : L"Only since " + formatUtcDate(h.windowStartUnixMs) +
                                       L", where the System log begins; the card was installed earlier, on " +
                                       formatUtcDate(*d.firstInstallUnixMs) + L", so its real total is higher",
                             kEstimate));
        }
        out.components.push_back(std::move(c));
    }
}

void addMonitors(const LifetimeInputs& in, LifetimeOutput& out) {
    if (!in.monitors) return;  // Monitors are optional extras; a failure to list them is not news.
    const int maxYear = static_cast<int>(civilFromDays(in.nowUnixMs / 86'400'000).year);
    std::size_t n = 0;
    for (const MonitorReading& m : *in.monitors) {
        const std::wstring name = m.description.empty() ? L"Monitor " + std::to_wstring(n + 1) : m.description;
        Component c{std::wstring(kMonitorIdPrefix) + std::to_wstring(n++), Category::System, name, {}};
        auto& p = c.properties;
        if (!m.edid) {
            p.push_back(prop(L"lifetime.monitor_made", Unavailable{m.edid.error()}, kEdid));
        } else if (auto e = parseEdid(*m.edid, maxYear); !e) {
            p.push_back(prop(L"lifetime.monitor_made", Unavailable{e.error()}, kEdid));
        } else {
            if (!e->modelName.empty()) c.name = e->modelName;
            p.push_back(prop(L"lifetime.monitor_maker", e->manufacturerId, kEdid));
            if (!e->modelName.empty()) p.push_back(prop(L"lifetime.monitor_model", e->modelName, kEdid));
            const std::wstring made = describeManufactureDate(*e);
            p.push_back(prop(L"lifetime.monitor_made",
                             made.empty() ? Value(Unavailable{L"The monitor's EDID gives no usable manufacture date"}) : Value(made),
                             kEdid));
        }
        p.push_back(prop(L"lifetime.device_first_installed", dateOf(m.firstInstallUnixMs), kFirstInstall));
        out.components.push_back(std::move(c));
    }
}

}  // namespace

double hoursOf(std::int64_t ms) { return std::round(static_cast<double>(ms) / 360'000.0) / 10.0; }

bool isSoftwareDisplayDevice(std::wstring_view d) {
    for (std::wstring_view s : {L"Microsoft Basic Display", L"Microsoft Remote Display", L"Microsoft Hyper-V Video", L"Microsoft Basic Render"})
        if (d.size() >= s.size() && equalsNoCase(d.substr(0, s.size()), s)) return true;
    return false;
}

LifetimeOutput buildLifetime(const LifetimeInputs& in) {
    LifetimeOutput out;
    addUptime(in, out);
    addHistory(in, out);
    addGpus(in, out);
    addMonitors(in, out);
    return out;
}

std::wstring_view propertyLabel(std::wstring_view key) {
    struct Label {
        std::wstring_view key, text;
    };
    static constexpr Label kLabels[] = {
        {L"lifetime.uptime_h", L"Uptime (Windows kernel running)"},
        {L"lifetime.kernel_started", L"Windows kernel started"},
        {L"lifetime.awake_since_start_h", L"Awake since then (sleep excluded)"},
        {L"lifetime.fast_startup", L"Fast Startup"},
        {L"lifetime.last_power_on", L"Last power-on"},
        {L"lifetime.last_power_on_kind", L"Type of last power-on"},
        {L"lifetime.awake_since_power_on_h", L"Awake since last power-on"},
        {L"lifetime.log_since", L"System log begins"},
        {L"lifetime.log_days", L"History covered"},
        {L"lifetime.awake_h", L"Awake time (at least)"},
        {L"lifetime.awake_per_day_h", L"Average awake time per day"},
        {L"lifetime.boots", L"Starts (power-ons)"},
        {L"lifetime.cold_boots", L"Full starts and restarts"},
        {L"lifetime.fast_boots", L"Fast Startup starts"},
        {L"lifetime.resumes", L"Resumes from sleep or hibernation"},
        {L"lifetime.unknown_end_sessions", L"Sessions with no recorded end"},
        {L"lifetime.unknown_end_short", L"... of which under 10 minutes"},
        {L"lifetime.unknown_end_median_h", L"... median time to the next start"},
        {L"lifetime.unknown_end_span_h", L"... time between them and the next start (total)"},
        {L"lifetime.stops_while_off", L"Stops with no start before them"},
        {L"lifetime.event_counts", L"Events read from the log"},
        {L"lifetime.unexpected_shutdowns", L"Unexpected shutdowns logged"},
        {L"lifetime.log_capped", L"History shortened (too many events)"},
        {L"lifetime.device_first_installed", L"First installed"},
        {L"lifetime.device_last_connected", L"Last connected"},
        {L"lifetime.gpu_on_hours_estimate", L"On-time (estimate, at least)"},
        {L"lifetime.estimate_from", L"Estimate counts from"},
        {L"lifetime.estimate_note", L"About the estimate"},
        {L"lifetime.monitor_maker", L"Manufacturer id (EDID)"},
        {L"lifetime.monitor_model", L"Model (EDID)"},
        {L"lifetime.monitor_made", L"Manufactured"},
    };
    for (const Label& l : kLabels)
        if (l.key == key) return l.text;
    return key;
}

}  // namespace pchc::lifetime
