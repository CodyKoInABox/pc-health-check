#include "core/events/stability_report.h"

#include <algorithm>
#include <cmath>

#include "core/events/aggregate.h"
#include "core/export/timefmt.h"
#include "core/rules/facts.h"
#include "core/text.h"

namespace pchc::events {
namespace {

std::wstring formatDisplayUtc(std::int64_t unixMs) { return utf8ToWide(exporting::formatDisplayUtc(unixMs)); }

Property prop(std::wstring key, Value v, std::wstring source, std::wstring unit = {}) {
    return {std::move(key), std::move(v), std::move(unit), std::move(source)};
}

std::wstring logSource(const std::wstring& channel) { return channel + L" event log"; }

std::wstring oneLine(const ClassifiedEvent& e) {
    std::wstring s = formatDisplayUtc(e.timeUnixMs) + L": " + e.summary;
    if (!e.detail.empty()) s += L" (" + e.detail + L")";
    return s;
}

void addCounts(Component& c, const Aggregate& a, const LogScan& log) {
    const std::wstring source = logSource(log.channel);
    for (int i = 0; i < kSignalCount; ++i) {
        const Signal s = static_cast<Signal>(i);
        if (log.channel != channelOf(s)) continue;
        const std::wstring key = factKeyOf(s);
        if (log.error) {
            c.properties.push_back(prop(key, Unavailable{L"Could not read the " + source + L": " + *log.error}, source));
            continue;
        }
        const SignalStats& st = a.of(s);
        c.properties.push_back(prop(key, Value{std::int64_t{st.recent}}, source));
        if (st.total == 0) continue;
        c.properties.push_back(prop(key + L".count_90d", Value{std::int64_t{st.total}}, source));
        c.properties.push_back(prop(key + L".first_seen", Value{formatDisplayUtc(*st.firstSeen)}, source));
        c.properties.push_back(prop(key + L".last_seen", Value{formatDisplayUtc(*st.lastSeen)}, source));
        std::size_t n = 0;
        for (const Incident& inc : a.incidents) {
            if (inc.event.signal != s) continue;
            if (++n > kRecentEvidence) break;
            c.properties.push_back(prop(key + L".recent." + std::to_wstring(n), Value{oneLine(inc.event)}, source));
        }
    }
    if (log.capped)
        c.properties.push_back(prop(L"events.scan_note." + log.channel,
                                    Value{L"Only the newest matching records of the " + source +
                                          L" were read; counts are a lower bound"},
                                    source));
}

Component incidentComponent(const Incident& inc, std::size_t n) {
    const ClassifiedEvent& e = inc.event;
    const std::wstring source = logSource(channelOf(e.signal));
    Component c;
    c.id = kIncidentIdPrefix + std::to_wstring(n);
    c.category = Category::Stability;
    c.name = std::wstring(toString(e.signal));
    auto add = [&](const wchar_t* key, Value v) { c.properties.push_back(prop(key, std::move(v), source)); };
    add(L"time_unix_ms", Value{e.timeUnixMs});
    add(L"time", Value{formatDisplayUtc(e.timeUnixMs)});
    add(L"provider", Value{e.provider});
    add(L"event_id", Value{std::int64_t{e.eventId}});
    add(L"summary", Value{e.summary});
    if (!e.detail.empty()) add(L"detail", Value{e.detail});
    if (e.bugcheckCode) add(L"bugcheck_code", Value{formatBugcheck(*e.bugcheckCode)});
    if (!e.message.empty()) add(L"message", Value{e.message});
    if (!inc.alsoLogged.empty()) add(L"also_logged", Value{join(inc.alsoLogged, L", ")});
    return c;
}

void addDumps(std::vector<Component>& out, const StabilityInputs& in) {
    if (!in.minidumps && !in.memoryDump) return;
    Component summary;
    summary.id = kDumpsComponentId;
    summary.category = Category::Stability;
    summary.name = L"Crash dumps";
    std::vector<const DumpFile*> files;
    if (in.minidumps) {
        const DumpScan& d = *in.minidumps;
        summary.properties.push_back(
            prop(L"dumps.minidumps",
                 d.error ? Value{Unavailable{L"Could not list " + d.location + L": " + *d.error}}
                         : Value{std::int64_t(d.files.size())},
                 d.location));
        for (const DumpFile& f : d.files) files.push_back(&f);
    }
    if (in.memoryDump) {
        const DumpScan& d = *in.memoryDump;
        Value v = d.error ? Value{Unavailable{L"Could not read " + d.location + L": " + *d.error}}
                  : d.files.empty() ? Value{std::wstring(L"Not present")}
                                    : Value{L"Present, " + formatFileSize(d.files.front().sizeBytes) + L", written " +
                                            formatDisplayUtc(d.files.front().modifiedUnixMs)};
        summary.properties.push_back(prop(L"dumps.memory_dmp", std::move(v), d.location));
        for (const DumpFile& f : d.files) files.push_back(&f);
    }
    out.push_back(std::move(summary));

    std::stable_sort(files.begin(), files.end(),
                     [](const DumpFile* a, const DumpFile* b) { return a->modifiedUnixMs > b->modifiedUnixMs; });
    std::size_t n = 0;
    for (const DumpFile* f : files) {
        Component c;
        c.id = kDumpFileIdPrefix + std::to_wstring(++n);
        c.category = Category::Stability;
        const std::size_t slash = f->path.find_last_of(L"\\/");
        c.name = slash == std::wstring::npos ? f->path : f->path.substr(slash + 1);
        const std::wstring source = L"Crash dump file";
        c.properties.push_back(prop(L"path", Value{f->path}, source));
        c.properties.push_back(prop(L"time_unix_ms", Value{f->modifiedUnixMs}, source));
        c.properties.push_back(prop(L"time", Value{formatDisplayUtc(f->modifiedUnixMs)}, source));
        c.properties.push_back(prop(L"size_bytes", Value{static_cast<std::int64_t>(f->sizeBytes)}, source, L"bytes"));
        c.properties.push_back(prop(L"bugcheck_code",
                                    f->bugcheckCode ? Value{formatBugcheck(*f->bugcheckCode)}
                                                    : Value{Unavailable{f->headerNote.empty() ? std::wstring(L"Header not read")
                                                                                              : f->headerNote}},
                                    L"Crash dump header"));
        out.push_back(std::move(c));
    }
}

}  // namespace

std::wstring formatFileSize(std::uint64_t bytes) {
    const double kb = static_cast<double>(bytes) / 1024.0;
    const double mb = kb / 1024.0;
    auto one = [](double v) { return formatValue(Value{std::round(v * 10.0) / 10.0}); };
    if (mb >= 1024.0) return one(mb / 1024.0) + L" GB";
    if (kb >= 1024.0) return one(mb) + L" MB";
    return one(kb) + L" KB";
}

const wchar_t* channelOf(Signal s) {
    return s == Signal::AppCrash || s == Signal::AppHang ? L"Application" : L"System";
}

const wchar_t* factKeyOf(Signal s) {
    switch (s) {
        case Signal::WheaFatal: return rules::fact::kEventsWhea;
        case Signal::WheaCorrected: return rules::fact::kEventsWheaCorrected;
        case Signal::BugCheck: return rules::fact::kEventsBugchecks;
        case Signal::UnexpectedShutdown: return rules::fact::kEventsUnexpectedShutdowns;
        case Signal::DiskError: return rules::fact::kEventsDiskErrors;
        case Signal::FsCorruption: return rules::fact::kEventsFsCorruption;
        case Signal::GpuReset: return rules::fact::kEventsGpuResets;
        case Signal::AppCrash: return rules::fact::kEventsAppCrashes;
        case Signal::AppHang: return rules::fact::kEventsAppHangs;
    }
    return L"";
}

std::vector<Component> buildStabilityComponents(const StabilityInputs& in) {
    std::vector<ClassifiedEvent> all;
    for (const LogScan& log : in.logs)
        if (!log.error) all.insert(all.end(), log.events.begin(), log.events.end());
    const Aggregate a = aggregate(std::move(all), in.nowMs, kRecentDays, kHistoryDays);

    std::vector<Component> out;
    Component events;
    events.id = kEventsComponentId;
    events.category = Category::Stability;
    events.name = L"Event log";
    events.properties.push_back(prop(rules::fact::kEventsWindowDays, Value{std::int64_t{kRecentDays}}, L"Scan settings", L"days"));
    events.properties.push_back(prop(L"events.history_days", Value{std::int64_t{kHistoryDays}}, L"Scan settings", L"days"));
    for (const LogScan& log : in.logs) addCounts(events, a, log);
    if (!a.bugcheckCodes.empty()) {
        std::vector<std::wstring> codes;
        for (std::uint32_t code : a.bugcheckCodes) codes.push_back(formatBugcheck(code));
        events.properties.push_back(prop(std::wstring(rules::fact::kEventsBugchecks) + L".stop_codes",
                                         Value{join(codes, L", ")}, logSource(L"System")));
    }
    if (in.reliability) {
        const ReliabilityReading& r = *in.reliability;
        const std::wstring source = L"Reliability Monitor (WMI)";
        if (r.error) {
            events.properties.push_back(prop(rules::fact::kEventsReliabilityIndex, Unavailable{*r.error}, source));
        } else {
            events.properties.push_back(
                prop(rules::fact::kEventsReliabilityIndex, Value{std::round(r.index * 10.0) / 10.0}, source));
            events.properties.push_back(prop(std::wstring(rules::fact::kEventsReliabilityIndex) + L".as_of",
                                             Value{formatDisplayUtc(r.timeUnixMs)}, source));
        }
    }
    if (a.incidents.size() > kMaxListedIncidents)
        events.properties.push_back(prop(L"events.listed_note",
                                         Value{L"Only the newest " + std::to_wstring(kMaxListedIncidents) + L" of " +
                                               std::to_wstring(a.incidents.size()) + L" events are listed"},
                                         L"Scan settings"));
    out.push_back(std::move(events));

    const std::size_t listed = std::min(a.incidents.size(), kMaxListedIncidents);
    for (std::size_t i = 0; i < listed; ++i) out.push_back(incidentComponent(a.incidents[i], i + 1));
    addDumps(out, in);
    return out;
}

}  // namespace pchc::events
