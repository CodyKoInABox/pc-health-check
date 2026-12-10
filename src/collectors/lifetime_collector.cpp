#include "collectors/lifetime_collector.h"

#include <windows.h>

#include <algorithm>

#include "core/lifetime/lifetime_report.h"
#include "core/lifetime/power_history.h"
#include "core/text.h"
#include "platform/eventlog.h"
#include "platform/lifetime.h"

namespace pchc {
namespace {

std::int64_t nowUnixMs() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    const std::uint64_t ticks = (std::uint64_t{ft.dwHighDateTime} << 32) | ft.dwLowDateTime;
    return static_cast<std::int64_t>((ticks - 116444736000000000ull) / 10000);
}

// Reads the start / sleep / shutdown markers of the whole System log and rebuilds the timeline.
Result<lifetime::PowerHistory> readPowerHistory(const CollectContext& ctx, std::int64_t now) {
    auto oldest = platform::oldestEventUnixMs(L"System");
    if (!oldest) return Result<lifetime::PowerHistory>::fail(L"The System event log could not be read: " + oldest.error());
    std::vector<lifetime::PowerMarker> markers;
    bool capped = false;
    std::vector<std::pair<std::wstring, std::size_t>> counts;
    std::int64_t windowStart = *oldest;
    platform::EventReadOptions options;
    options.maxRecords = 20000;
    options.formatMessages = false;
    options.cancel = ctx.cancelFlag;
    for (const events::EventQuery& q : lifetime::powerHistoryQueries()) {
        if (ctx.cancelled()) break;
        auto read = platform::readEvents(q.channel, q.xpath, options);
        if (!read) return Result<lifetime::PowerHistory>::fail(L"The System event log could not be read: " + read.error());
        // A capped query returned only its newest records: the window starts at its oldest one.
        if (read->capped && !read->records.empty()) windowStart = std::max(windowStart, read->records.back().timeUnixMs);
        capped = capped || read->capped;
        for (const events::EventRecord& r : read->records) {
            lifetime::appendPowerMarkers(r, markers);
            lifetime::tallyPowerEvent(r, counts);
        }
    }
    lifetime::PowerHistory history = lifetime::buildPowerHistory(std::move(markers), windowStart, now, capped);
    std::sort(counts.begin(), counts.end());
    history.eventCounts = std::move(counts);
    return history;
}

class LifetimeCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        static constexpr CollectorInfo kInfo{L"system.lifetime", L"Uptime and lifetime", Category::System, Access::User,
                                             Intensity::Passive, 1};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        lifetime::LifetimeInputs in;
        in.nowUnixMs = nowUnixMs();
        in.uptimeMs = platform::tickUptimeMs();
        in.awakeSinceStartMs = platform::unbiasedAwakeMs();
        in.fastStartup = platform::fastStartupEnabled();
        ctx.step(L"Reading the power-on history from the System log", 0.1);
        in.history = readPowerHistory(ctx, in.nowUnixMs);
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        ctx.step(L"Reading device install dates", 0.7);
        in.gpus = platform::displayAdapterDates();
        ctx.step(L"Reading monitor EDID", 0.85);
        in.monitors = platform::monitorReadings();

        lifetime::LifetimeOutput built = lifetime::buildLifetime(in);
        out.components = std::move(built.components);
        out.findings = std::move(built.findings);

        std::vector<std::wstring> gaps;
        if (!in.history) gaps.push_back(L"no power-on history (" + in.history.error() + L")");
        if (!in.gpus) gaps.push_back(in.gpus.error());
        if (!gaps.empty()) {
            out.outcome = RunOutcome::Partial;
            out.message = join(gaps, L"; ") + L".";
        }
    }
};

}  // namespace

std::unique_ptr<Collector> createLifetimeCollector() { return std::make_unique<LifetimeCollector>(); }

}  // namespace pchc
