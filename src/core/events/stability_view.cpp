#include "core/events/stability_view.h"

#include <algorithm>
#include <set>

#include "core/events/classify.h"
#include "core/events/stability_report.h"
#include "core/text.h"

namespace pchc::events {
namespace {

bool startsWith(const std::wstring& s, const wchar_t* prefix) { return s.rfind(prefix, 0) == 0; }

const Property* find(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

std::wstring text(const Component& c, std::wstring_view key) {
    const Property* p = find(c, key);
    const auto* s = p ? std::get_if<std::wstring>(&p->value) : nullptr;
    return s ? *s : std::wstring{};
}

std::optional<std::int64_t> integer(const Component& c, std::wstring_view key) {
    const Property* p = find(c, key);
    const auto* v = p ? std::get_if<std::int64_t>(&p->value) : nullptr;
    return v ? std::optional<std::int64_t>(*v) : std::nullopt;
}

// Severity of one record of this kind, matching how the rules treat a single occurrence.
Status statusOfType(const std::wstring& type) {
    for (int i = 0; i < kSignalCount; ++i) {
        const Signal s = static_cast<Signal>(i);
        if (type != toString(s)) continue;
        switch (s) {
            case Signal::WheaFatal:
            case Signal::FsCorruption: return Status::Confirmed;
            case Signal::BugCheck:
            case Signal::UnexpectedShutdown:
            case Signal::DiskError:
            case Signal::GpuReset: return Status::Possible;
            default: return Status::Info;
        }
    }
    return Status::Info;
}

}  // namespace

std::vector<StabilityRow> stabilityRows(const Report& report) {
    std::vector<StabilityRow> notes, timed;
    std::set<std::wstring> seenReasons;
    std::vector<std::wstring> readLogs;  // Logs whose counts are available.
    for (std::size_t i = 0; i < report.components.size(); ++i) {
        const Component& c = report.components[i];
        if (c.id == kEventsComponentId || c.id == kDumpsComponentId) {
            for (int s = 0; s < kSignalCount && c.id == kEventsComponentId; ++s) {
                const Property* p = find(c, factKeyOf(static_cast<Signal>(s)));
                const std::wstring log = channelOf(static_cast<Signal>(s));
                if (p && isAvailable(p->value) && std::find(readLogs.begin(), readLogs.end(), log) == readLogs.end())
                    readLogs.push_back(log);
            }
            for (const Property& p : c.properties) {
                if (const auto* u = std::get_if<Unavailable>(&p.value)) {
                    if (seenReasons.insert(u->reason).second)
                        notes.push_back({std::nullopt, L"Not checked", p.source, L"", u->reason, Status::Unavailable, i});
                } else if (startsWith(p.key, L"events.scan_note.") || p.key == L"events.listed_note") {
                    notes.push_back({std::nullopt, L"Note", p.source, L"", std::get<std::wstring>(p.value), Status::Info, i});
                }
            }
        } else if (startsWith(c.id, kIncidentIdPrefix)) {
            StabilityRow r;
            r.timeUnixMs = integer(c, L"time_unix_ms");
            r.type = c.name;
            r.source = text(c, L"provider");
            if (const auto id = integer(c, L"event_id")) r.eventId = std::to_wstring(*id);
            r.details = text(c, L"summary");
            if (const std::wstring d = text(c, L"detail"); !d.empty()) r.details += L": " + d;
            r.status = statusOfType(c.name);
            r.component = i;
            timed.push_back(std::move(r));
        } else if (startsWith(c.id, kDumpFileIdPrefix)) {
            StabilityRow r;
            r.timeUnixMs = integer(c, L"time_unix_ms");
            r.type = L"Crash dump";
            r.source = c.name;
            const Property* code = find(c, L"bugcheck_code");
            const auto* u = code ? std::get_if<Unavailable>(&code->value) : nullptr;
            r.details = code && !u ? L"Stop code " + std::get<std::wstring>(code->value)
                                   : L"Stop code not read" + (u ? L" (" + u->reason + L")" : std::wstring{});
            if (const auto size = integer(c, L"size_bytes")) r.details += L", " + formatFileSize(static_cast<std::uint64_t>(*size));
            r.status = Status::Info;
            r.component = i;
            timed.push_back(std::move(r));
        }
    }
    std::stable_sort(timed.begin(), timed.end(),
                     [](const StabilityRow& a, const StabilityRow& b) { return a.timeUnixMs > b.timeUnixMs; });
    if (!readLogs.empty() && timed.empty())
        notes.push_back({std::nullopt, L"No events", join(readLogs, L" / ") + (readLogs.size() > 1 ? L" event logs" : L" event log"), L"",
                         L"No stability events were recorded in the last " + std::to_wstring(kHistoryDays) + L" days",
                         Status::Ok, std::nullopt});
    notes.insert(notes.end(), std::make_move_iterator(timed.begin()), std::make_move_iterator(timed.end()));
    return notes;
}

std::wstring describeStabilityComponent(const Component& c, const std::function<std::wstring(std::int64_t)>& localTime) {
    std::wstring out = c.name + L"\r\n";
    if (const auto t = integer(c, L"time_unix_ms")) out += L"Time: " + localTime(*t) + L" (" + text(c, L"time") + L")\r\n";
    auto line = [&](const wchar_t* label, const std::wstring& value) {
        if (!value.empty()) out += std::wstring(label) + L": " + value + L"\r\n";
    };
    if (startsWith(c.id, kIncidentIdPrefix)) {
        const auto id = integer(c, L"event_id");
        line(L"Event", text(c, L"provider") + (id ? L", event ID " + std::to_wstring(*id) : L""));
        if (!c.properties.empty()) line(L"Log", c.properties.front().source);
        line(L"What it means", text(c, L"summary"));
        line(L"Detail", text(c, L"detail"));
        line(L"Stop code", text(c, L"bugcheck_code"));
        line(L"Windows message", text(c, L"message"));
        line(L"Also logged for the same restart", text(c, L"also_logged"));
    } else if (startsWith(c.id, kDumpFileIdPrefix)) {
        line(L"File", text(c, L"path"));
        if (const auto size = integer(c, L"size_bytes")) line(L"Size", formatFileSize(static_cast<std::uint64_t>(*size)));
        const Property* code = find(c, L"bugcheck_code");
        if (const auto* u = code ? std::get_if<Unavailable>(&code->value) : nullptr) line(L"Stop code", L"not read (" + u->reason + L")");
        else line(L"Stop code", text(c, L"bugcheck_code"));
        out += L"\r\nOnly the file's date, size and header were read; the dump itself is not analysed.\r\n";
    } else {
        for (const Property& p : c.properties) {
            std::wstring v = formatValue(p.value);
            if (const auto* u = std::get_if<Unavailable>(&p.value)) v += L" (" + u->reason + L")";
            line(p.key.c_str(), v);
        }
    }
    return out;
}

}  // namespace pchc::events
