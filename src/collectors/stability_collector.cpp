#include "collectors/stability_collector.h"

#include <windows.h>

#include <cwctype>
#include <map>

#include "core/cim.h"
#include "core/events/stability_report.h"
#include "core/text.h"
#include "platform/com.h"
#include "platform/crash_dumps.h"
#include "platform/eventlog.h"
#include "platform/wmi.h"

namespace pchc {
namespace {

std::int64_t nowUnixMs() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    const std::uint64_t ticks = (std::uint64_t{ft.dwHighDateTime} << 32) | ft.dwLowDateTime;
    return static_cast<std::int64_t>((ticks - 116444736000000000ull) / 10000);
}

events::ReliabilityReading readReliability() {
    events::ReliabilityReading r;
    const platform::ComApartment com;
    if (!com.ok()) {
        r.error = L"COM could not be initialized";
        return r;
    }
    auto wmi = platform::WmiConnection::connect();
    if (!wmi) {
        r.error = wmi.error();
        return r;
    }
    platform::WmiQueryOptions options;
    options.maxRows = 20000;
    auto rows = wmi->query(L"SELECT SystemStabilityIndex, TimeGenerated FROM Win32_ReliabilityStabilityMetrics", options);
    if (!rows) {
        r.error = rows.error();
        return r;
    }
    bool found = false;
    for (const platform::WmiRow& row : rows->rows) {
        const Value* index = row.find(L"SystemStabilityIndex");
        const Value* time = row.find(L"TimeGenerated");
        const auto* idx = index ? std::get_if<double>(index) : nullptr;
        const auto* text = time ? std::get_if<std::wstring>(time) : nullptr;
        const auto when = text ? parseCimDateTime(*text) : std::nullopt;
        if (!idx || !when) continue;
        if (!found || when->unixMs > r.timeUnixMs) {
            r.index = *idx;
            r.timeUnixMs = when->unixMs;
            found = true;
        }
    }
    if (!found)
        r.error = L"Reliability Monitor has no data on this computer (its data collection task may be disabled)";
    return r;
}

}  // namespace

const CollectorInfo& StabilityCollector::info() const noexcept {
    static constexpr CollectorInfo kInfo{L"stability.events", L"Stability history (event logs, crash dumps)",
                                         Category::Stability, Access::PrefersAdmin, Intensity::Passive, 3};
    return kInfo;
}

void StabilityCollector::collect(const CollectContext& ctx, CollectorOutput& out) {
    events::StabilityInputs in;
    in.nowMs = nowUnixMs();

    std::map<std::wstring, events::LogScan> logs;
    std::size_t unparsed = 0;
    const auto queries = events::eventQueries(events::kHistoryDays);
    platform::EventReadOptions options;
    options.cancel = ctx.cancelFlag;
    for (std::size_t i = 0; i < queries.size(); ++i) {
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        const events::EventQuery& q = queries[i];
        ctx.step(L"Reading the " + std::wstring(q.channel) + L" event log",
                 0.7 * static_cast<double>(i) / static_cast<double>(queries.size()));
        events::LogScan& log = logs[q.channel];
        log.channel = q.channel;
        if (log.error) continue;
        auto read = platform::readEvents(q.channel, q.xpath, options);
        if (!read) {
            log.error = read.error();
            log.events.clear();
            continue;
        }
        log.capped = log.capped || read->capped;
        unparsed += read->unparsed;
        for (const events::EventRecord& r : read->records)
            if (auto e = events::classify(r)) log.events.push_back(std::move(*e));
    }
    if (ctx.cancelled()) {
        out.outcome = RunOutcome::Cancelled;
        return;
    }
    for (const wchar_t* channel : {L"System", L"Application"})
        if (auto it = logs.find(channel); it != logs.end()) in.logs.push_back(std::move(it->second));

    ctx.step(L"Looking for crash dumps", 0.75);
    const platform::DumpLocations where = platform::dumpLocations();
    in.minidumps = platform::scanDumpFolder(where.minidumpDir);
    in.memoryDump = platform::scanDumpFile(where.memoryDump);

    ctx.step(L"Reading the Reliability Monitor index", 0.85);
    in.reliability = readReliability();

    out.components = events::buildStabilityComponents(in);

    std::vector<std::wstring> gaps;
    for (const events::LogScan& log : in.logs)
        if (log.error) gaps.push_back(L"the " + log.channel + L" event log could not be read (" + *log.error + L")");
    if (in.minidumps->error)
        gaps.push_back(L"the crash dump folder could not be listed (" + *in.minidumps->error +
                       (ctx.elevated ? L")" : L"; run as administrator to include it)"));
    if (in.reliability->error) gaps.push_back(L"no Reliability Monitor index (" + *in.reliability->error + L")");
    if (unparsed > 0) gaps.push_back(std::to_wstring(unparsed) + L" event record(s) could not be decoded and were skipped");
    if (!gaps.empty()) {
        out.outcome = RunOutcome::Partial;
        std::wstring msg = join(gaps, L"; ");
        msg[0] = static_cast<wchar_t>(towupper(msg[0]));
        out.message = msg + L".";
    }
}

}  // namespace pchc
