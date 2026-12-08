#include "collectors/system_overview_collector.h"

#include "core/overview/system_overview.h"
#include "platform/sysinfo.h"

namespace pchc {
namespace {

class SystemOverviewCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        static constexpr CollectorInfo kInfo{L"system.overview", L"System overview", Category::System, Access::User,
                                             Intensity::Passive, 2};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        ctx.step(L"Reading Windows, firmware and hardware identity", 0.1);
        const overview::SystemRaw raw = platform::gatherSystemRaw();
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        ctx.step(L"Summarizing", 0.9);
        overview::SystemOverview built = overview::buildSystemOverview(raw);

        std::size_t unavailable = 0;
        for (const Finding& f : built.findings) unavailable += f.status == Status::Unavailable;
        out.components = std::move(built.components);
        out.findings = std::move(built.findings);
        if (unavailable > 0) {
            out.outcome = RunOutcome::Partial;
            out.message = std::to_wstring(unavailable) + L" of the overview checks could not read their data; see the findings for the reasons.";
        }
    }
};

}  // namespace

std::unique_ptr<Collector> createSystemOverviewCollector() { return std::make_unique<SystemOverviewCollector>(); }

}  // namespace pchc
