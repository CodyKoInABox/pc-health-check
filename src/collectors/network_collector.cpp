#include "collectors/network_collector.h"

#include <windows.h>

#include "core/network/network_events.h"
#include "core/network/network_report.h"
#include "core/text.h"
#include "platform/eventlog.h"
#include "platform/network.h"

namespace pchc {
namespace {

std::int64_t nowUnixMs() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const std::uint64_t t = (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    return static_cast<std::int64_t>(t / 10'000ull) - 11'644'473'600'000ll;  // 100 ns since 1601 -> ms since 1970
}

class NetworkCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        static constexpr CollectorInfo kInfo{L"network", L"Network adapters", Category::Configuration, Access::User, Intensity::Passive, 2};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        network::NetworkInputs in;
        ctx.step(L"Reading the network adapters", 0.0);
        in.adapters = platform::scanNetworkAdapters(ctx.cancelFlag);
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }

        ctx.step(L"Reading network driver events", 0.6);
        platform::EventReadOptions options;
        options.cancel = ctx.cancelFlag;
        options.formatMessages = false;
        auto read = platform::readEvents(L"System", network::networkEventQuery(network::kNetworkEventDays), options);
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        if (read) {
            std::vector<network::NetworkEvent> events;
            for (const events::EventRecord& r : read->records)
                if (auto e = network::classifyNetworkEvent(r)) events.push_back(std::move(*e));
            in.events = network::groupNetworkEvents(events, nowUnixMs(), network::kNetworkEventDays);
            in.eventsCapped = read->capped;
        } else {
            in.events = Result<std::vector<network::NetworkEventGroup>>::fail(read.error());
        }

        out.components = network::buildNetworkComponents(in);

        std::vector<std::wstring> gaps;
        if (!in.adapters) gaps.push_back(L"the list of network adapters could not be read (" + in.adapters.error() + L")");
        if (!in.events) gaps.push_back(L"the System event log could not be read (" + in.events.error() + L")");
        if (in.adapters) {
            std::size_t noIp = 0, noWifi = 0;
            for (const network::AdapterSnapshot& a : *in.adapters) {
                if (!a.ip && a.media == network::MediaState::Connected) ++noIp;
                if (a.wifi && !*a.wifi) ++noWifi;
            }
            if (noIp > 0) gaps.push_back(std::to_wstring(noIp) + L" connected adapter(s) had no IP configuration to read");
            if (noWifi > 0) gaps.push_back(std::to_wstring(noWifi) + L" Wi-Fi adapter(s) could not report their signal");
        }
        if (in.eventsCapped) gaps.push_back(L"more network events existed than were read");
        if (!gaps.empty()) {
            out.outcome = (!in.adapters && !in.events) ? RunOutcome::Failed : RunOutcome::Partial;
            std::wstring msg = join(gaps, L"; ");
            msg[0] = static_cast<wchar_t>(towupper(msg[0]));
            out.message = msg + L".";
        }
    }
};

}  // namespace

std::unique_ptr<Collector> createNetworkCollector() { return std::make_unique<NetworkCollector>(); }

}  // namespace pchc
