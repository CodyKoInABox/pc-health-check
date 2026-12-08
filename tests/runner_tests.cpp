#include <stdexcept>

#include "core/runner.h"
#include "test_support.h"

using namespace pchc;

namespace {

class FakeCollector final : public Collector {
public:
    explicit FakeCollector(CollectorInfo info, std::function<void(const CollectContext&, CollectorOutput&)> body)
        : info_(info), body_(std::move(body)) {}
    const CollectorInfo& info() const noexcept override { return info_; }
    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        ++calls;
        body_(ctx, out);
    }
    int calls = 0;

private:
    CollectorInfo info_;
    std::function<void(const CollectContext&, CollectorOutput&)> body_;
};

CollectorInfo infoFor(std::wstring_view id, Access access = Access::User, Intensity intensity = Intensity::Passive,
                      unsigned weight = 1) {
    return CollectorInfo{id, id, Category::System, access, intensity, weight};
}

auto addFinding(Status s) {
    return [s](const CollectContext&, CollectorOutput& out) {
        Finding f;
        f.status = s;
        out.findings.push_back(f);
        out.components.push_back(Component{L"c", Category::System, L"c", {}});
    };
}

}  // namespace

TEST_CASE("runner merges outputs and records one run per collector") {
    FakeCollector a(infoFor(L"a"), addFinding(Status::Ok));
    FakeCollector b(infoFor(L"b"), addFinding(Status::Possible));
    Collector* list[] = {&a, &b};
    std::atomic<bool> cancel{false};
    const Report r = runDiagnosis(list, RunOptions{.toolVersion = L"t"}, cancel, nullptr);
    CHECK(r.findings.size() == 2 && r.components.size() == 2);
    CHECK(r.runs.size() == 2);
    CHECK(r.runs[0].outcome == RunOutcome::Completed && r.runs[1].id == L"b");
    CHECK(r.toolVersion == L"t" && r.finishedUnixMs >= r.startedUnixMs);
}

TEST_CASE("admin-only collectors are skipped without elevation, run with it") {
    FakeCollector admin(infoFor(L"admin", Access::RequiresAdmin), addFinding(Status::Ok));
    Collector* list[] = {&admin};
    std::atomic<bool> cancel{false};
    Report r = runDiagnosis(list, RunOptions{.elevated = false, .includeActiveTests = false}, cancel, nullptr);
    CHECK(admin.calls == 0 && r.runs[0].outcome == RunOutcome::Skipped && !r.runs[0].message.empty());
    r = runDiagnosis(list, RunOptions{.elevated = true, .includeActiveTests = false}, cancel, nullptr);
    CHECK(admin.calls == 1 && r.runs[0].outcome == RunOutcome::Completed);
}

TEST_CASE("active tests never run unless opted in") {
    FakeCollector stress(infoFor(L"stress", Access::User, Intensity::Active), addFinding(Status::Ok));
    Collector* list[] = {&stress};
    std::atomic<bool> cancel{false};
    Report r = runDiagnosis(list, RunOptions{.elevated = true, .includeActiveTests = false}, cancel, nullptr);
    CHECK(stress.calls == 0 && r.runs[0].outcome == RunOutcome::Skipped);
    r = runDiagnosis(list, RunOptions{.elevated = true, .includeActiveTests = true}, cancel, nullptr);
    CHECK(stress.calls == 1);
}

TEST_CASE("a throwing collector is recorded as failed and the scan continues") {
    FakeCollector bad(infoFor(L"bad"), [](const CollectContext&, CollectorOutput&) {
        throw std::runtime_error("boom");
    });
    FakeCollector good(infoFor(L"good"), addFinding(Status::Ok));
    Collector* list[] = {&bad, &good};
    std::atomic<bool> cancel{false};
    const Report r = runDiagnosis(list, RunOptions{}, cancel, nullptr);
    CHECK(r.runs[0].outcome == RunOutcome::Failed);
    CHECK(r.runs[0].message.find(L"boom") != std::wstring::npos);
    CHECK(r.runs[1].outcome == RunOutcome::Completed && r.findings.size() == 1);
}

TEST_CASE("cancel keeps gathered data and marks the rest as not started") {
    std::atomic<bool> cancel{false};
    FakeCollector first(infoFor(L"first"), [&cancel](const CollectContext& ctx, CollectorOutput& out) {
        addFinding(Status::Ok)(ctx, out);
        cancel = true;  // User presses Cancel while this collector runs.
    });
    FakeCollector second(infoFor(L"second"), addFinding(Status::Ok));
    Collector* list[] = {&first, &second};
    const Report r = runDiagnosis(list, RunOptions{}, cancel, nullptr);
    CHECK(r.runs[0].outcome == RunOutcome::Cancelled && r.findings.size() == 1);
    CHECK(second.calls == 0 && r.runs[1].outcome == RunOutcome::Cancelled);
}

TEST_CASE("progress is weighted, monotonic and ends at 1") {
    FakeCollector light(infoFor(L"light", Access::User, Intensity::Passive, 1),
                        [](const CollectContext& ctx, CollectorOutput&) {
                            ctx.step(L"half", 0.5);
                            ctx.step(L"regress", 0.2);  // Must not move the bar backwards.
                        });
    FakeCollector heavy(infoFor(L"heavy", Access::User, Intensity::Passive, 3),
                        [](const CollectContext&, CollectorOutput&) {});
    Collector* list[] = {&light, &heavy};
    std::atomic<bool> cancel{false};
    std::vector<double> seen;
    runDiagnosis(list, RunOptions{}, cancel, [&](const ProgressUpdate& u) { seen.push_back(u.overall); });
    bool monotonic = true;
    for (std::size_t i = 1; i < seen.size(); ++i) monotonic = monotonic && seen[i] >= seen[i - 1];
    CHECK(monotonic);
    CHECK(!seen.empty() && seen.back() == 1.0);
    // After "light" (weight 1 of 4) finishes, the bar sits at 25%.
    bool sawQuarter = false;
    for (double v : seen) sawQuarter = sawQuarter || (v > 0.249 && v < 0.251);
    CHECK(sawQuarter);
}

TEST_CASE("an empty collector list yields an empty but valid report") {
    std::atomic<bool> cancel{false};
    const Report r = runDiagnosis({}, RunOptions{}, cancel, nullptr);
    CHECK(r.runs.empty() && r.findings.empty());
}
