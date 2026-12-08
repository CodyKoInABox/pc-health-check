#include "collectors/cpu_collector.h"

#include "core/cpu/cpu_report.h"
#include "platform/cpu.h"

namespace pchc {
namespace {

class CpuCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        // PrefersAdmin: the ACPI thermal zones (WMI ROOT\WMI) are usually readable only elevated.
        static constexpr CollectorInfo kInfo{L"cpu", L"Processor", Category::Processor, Access::PrefersAdmin,
                                             Intensity::Passive, 3};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        ctx.step(L"Reading processor identity and sampling clock, load and performance limit", 0.1);
        const platform::CpuSampling sampling;
        const cpu::CpuRaw raw = platform::gatherCpuRaw(sampling, [&] { return ctx.cancelled(); });
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        ctx.step(L"Summarizing", 0.95);
        cpu::CpuReport built = cpu::buildCpuReport(raw);
        out.components = std::move(built.components);
        out.findings = std::move(built.findings);

        std::wstring missing;
        auto note = [&](bool ok, const wchar_t* what) {
            if (ok) return;
            if (!missing.empty()) missing += L", ";
            missing += what;
        };
        note(raw.cpuid.ok(), L"CPUID");
        note(raw.topology.ok(), L"topology");
        note(raw.perf.ok(), L"performance counters");
        note(raw.acpiZones.ok(), L"ACPI thermal zones");
        if (!missing.empty()) {
            out.outcome = RunOutcome::Partial;
            out.message = L"Not available: " + missing + L". See the Processor tab for the reasons.";
        }
    }
};

}  // namespace

std::unique_ptr<Collector> createCpuCollector() { return std::make_unique<CpuCollector>(); }

}  // namespace pchc
