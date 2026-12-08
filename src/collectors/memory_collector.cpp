#include "collectors/memory_collector.h"

#include "core/memory/memory_report.h"
#include "platform/memory.h"

namespace pchc {
namespace {

class MemoryCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        static constexpr CollectorInfo kInfo{L"memory", L"Memory", Category::Memory, Access::User, Intensity::Passive, 2};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        ctx.step(L"Reading memory modules, commit, page file and memory test results", 0.1);
        const memory::MemoryRaw raw = platform::gatherMemoryRaw(ctx.cancelFlag);
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        ctx.step(L"Summarizing", 0.9);
        memory::MemoryReport built = memory::buildMemoryReport(raw);
        out.components = std::move(built.components);
        out.findings = std::move(built.findings);

        std::wstring missing;
        auto note = [&](bool ok, const wchar_t* what) {
            if (ok) return;
            missing += (missing.empty() ? L"" : L", ") + std::wstring(what);
        };
        note(raw.smbios.ok(), L"memory modules (SMBIOS)");
        note(raw.performance.ok(), L"commit");
        note(raw.pageFileUsage.ok(), L"page file usage");
        note(raw.diagnosticEvents.ok(), L"memory test results");
        if (!missing.empty()) {
            out.outcome = RunOutcome::Partial;
            out.message = L"Not available: " + missing + L". See the Memory tab for the reasons.";
        }
    }
};

}  // namespace

std::unique_ptr<Collector> createMemoryCollector() { return std::make_unique<MemoryCollector>(); }

}  // namespace pchc
