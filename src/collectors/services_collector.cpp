#include "collectors/services_collector.h"

#include <windows.h>

#include "core/services/service_events.h"
#include "core/services/services_report.h"
#include "core/text.h"
#include "platform/eventlog.h"
#include "platform/services.h"

namespace pchc {
namespace {

std::int64_t nowUnixMs() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const std::uint64_t t = (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return static_cast<std::int64_t>(t / 10'000ull) - 11'644'473'600'000ll;  // 100 ns since 1601 -> ms since 1970
}

class ServicesCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        static constexpr CollectorInfo kInfo{L"services", L"Services", Category::Configuration, Access::User, Intensity::Passive, 2};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        services::ServicesInputs in;
        ctx.step(L"Reading the Service Control Manager", 0.0);
        in.scan = platform::scanServices(ctx.cancelFlag);
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }

        ctx.step(L"Reading service failure events", 0.6);
        platform::EventReadOptions options;
        options.cancel = ctx.cancelFlag;
        options.formatMessages = false;
        auto read = platform::readEvents(L"System", services::serviceEventQuery(services::kServiceEventDays), options);
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        if (read) {
            std::vector<services::ServiceEvent> events;
            for (const events::EventRecord& r : read->records)
                if (auto e = services::classifyServiceEvent(r)) events.push_back(std::move(*e));
            in.events = services::groupServiceEvents(events, nowUnixMs(), services::kServiceEventDays);
            in.eventsCapped = read->capped;
        } else {
            in.events = Result<std::vector<services::ServiceEventGroup>>::fail(read.error());
        }

        out.components = services::buildServicesComponents(in);

        std::vector<std::wstring> gaps;
        if (!in.scan) gaps.push_back(L"the list of services could not be read (" + in.scan.error() + L")");
        if (!in.events) gaps.push_back(L"the System event log could not be read (" + in.events.error() + L")");
        if (in.scan) {
            std::size_t denied = 0;
            for (const services::ServiceSnapshot& s : *in.scan)
                if (!s.perUserInstance && !s.config) ++denied;
            if (denied > 0) gaps.push_back(std::to_wstring(denied) + L" service(s) refused to show their settings");
        }
        if (in.eventsCapped) gaps.push_back(L"more service events existed than were read");
        if (!gaps.empty()) {
            out.outcome = (!in.scan && !in.events) ? RunOutcome::Failed : RunOutcome::Partial;
            std::wstring msg = join(gaps, L"; ");
            msg[0] = static_cast<wchar_t>(towupper(msg[0]));
            out.message = msg + L".";
        }
    }
};

}  // namespace

std::unique_ptr<Collector> createServicesCollector() { return std::make_unique<ServicesCollector>(); }

}  // namespace pchc
