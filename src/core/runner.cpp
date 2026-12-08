#include "core/runner.h"

#include <algorithm>
#include <chrono>
#include <exception>
#include <iterator>

namespace pchc {
namespace {

std::int64_t unixNowMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::wstring widen(const char* s) {
    std::wstring out;
    for (; s && *s; ++s) out.push_back(static_cast<wchar_t>(static_cast<unsigned char>(*s)));
    return out;
}

// Maps one collector's own [0, 1] progress onto its slice of the overall bar.
class SliceProgress final : public ProgressSink {
public:
    SliceProgress(const ProgressFn& fn, ProgressUpdate base, double sliceStart, double sliceSize)
        : fn_(fn), base_(std::move(base)), start_(sliceStart), size_(sliceSize) {}

    void report(std::wstring_view message, double fraction) override {
        fraction = std::clamp(fraction, 0.0, 1.0);
        best_ = std::max(best_, fraction);  // Keep the overall bar monotonic.
        base_.message.assign(message);
        base_.overall = start_ + size_ * best_;
        if (fn_) fn_(base_);
    }

private:
    const ProgressFn& fn_;
    ProgressUpdate base_;
    double start_;
    double size_;
    double best_ = 0.0;
};

std::wstring skipReason(const CollectorInfo& info, const RunOptions& options) {
    if (info.intensity == Intensity::Active && !options.includeActiveTests)
        return L"Active test not selected (opt-in only).";
    if (info.access == Access::RequiresAdmin && !options.elevated)
        return L"Needs administrator rights. Use Tools > Restart as Administrator.";
    return {};
}

template <class T>
void append(std::vector<T>& dst, std::vector<T>& src) {
    dst.insert(dst.end(), std::make_move_iterator(src.begin()), std::make_move_iterator(src.end()));
}

}  // namespace

Report runDiagnosis(std::span<Collector* const> collectors, const RunOptions& options,
                    const std::atomic<bool>& cancel, const ProgressFn& onProgress) {
    Report report;
    report.toolVersion = options.toolVersion;
    report.machineName = options.machineName;
    report.elevated = options.elevated;
    report.startedUnixMs = unixNowMs();

    double totalWeight = 0.0;
    for (const Collector* c : collectors) totalWeight += std::max(1u, c->info().weight);

    double done = 0.0;
    for (std::size_t i = 0; i < collectors.size(); ++i) {
        Collector& collector = *collectors[i];
        const CollectorInfo& info = collector.info();
        const double slice = std::max(1u, info.weight) / totalWeight;

        CollectorRun run{std::wstring(info.id), std::wstring(info.name), RunOutcome::Completed, 0, {}};
        ProgressUpdate base{i, collectors.size(), run.name, {}, done};

        if (cancel.load()) {
            run.outcome = RunOutcome::Cancelled;
            run.message = L"Not started: diagnosis was cancelled.";
        } else if (std::wstring reason = skipReason(info, options); !reason.empty()) {
            run.outcome = RunOutcome::Skipped;
            run.message = std::move(reason);
        } else {
            SliceProgress sink(onProgress, base, done, slice);
            sink.report(L"Starting", 0.0);
            const CollectContext ctx{options.elevated, &cancel, &sink};
            CollectorOutput out;
            const auto t0 = std::chrono::steady_clock::now();
            try {
                collector.collect(ctx, out);
                run.outcome = out.outcome;
                run.message = std::move(out.message);
            } catch (const std::exception& e) {
                run.outcome = RunOutcome::Failed;
                run.message = L"Internal error: " + widen(e.what());
            } catch (...) {
                run.outcome = RunOutcome::Failed;
                run.message = L"Internal error (unknown exception).";
            }
            const auto elapsed = std::chrono::steady_clock::now() - t0;
            run.durationMs = static_cast<std::uint32_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
            if (cancel.load() && run.outcome == RunOutcome::Completed) {
                run.outcome = RunOutcome::Cancelled;
                run.message = L"Cancelled; data gathered so far is kept.";
            }
            // Whatever was gathered is real data, even from a failed or cancelled run.
            append(report.components, out.components);
            append(report.findings, out.findings);
        }

        done += slice;
        report.runs.push_back(std::move(run));
        if (onProgress) {
            base.message = std::wstring(toString(report.runs.back().outcome));
            base.overall = std::min(done, 1.0);
            onProgress(base);
        }
    }

    report.finishedUnixMs = unixNowMs();
    return report;
}

}  // namespace pchc
