#include "core/memory/diagnostics.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::memory;

namespace {
events::EventRecord event(std::uint32_t id, std::int64_t t, std::vector<std::pair<std::wstring, std::wstring>> data = {}) {
    events::EventRecord r;
    r.channel = L"System";
    r.provider = kMemoryDiagnosticsProvider;
    r.eventId = id;
    r.timeUnixMs = t;
    r.data = std::move(data);
    return r;
}
}  // namespace

TEST_CASE("memory diagnostic: pass, fail with details, fail without details") {
    CHECK(!latestDiagnostic({}));
    const auto pass = latestDiagnostic({event(1201, 1000), event(1101, 1000, {{L"CompletionType", L"Success"}, {L"NumBadPages", L"0"}})});
    CHECK(pass && pass->passed && pass->badPages == 0);

    const auto fail = latestDiagnostic({event(1202, 5000), event(1102, 5000, {{L"CompletionType", L"Fail"}, {L"NumBadPages", L"2"},
                                                                                  {L"NumPagesUnTested", L"2435"}})});
    CHECK(fail && !fail->passed && fail->badPages == 2 && fail->untestedPages == 2435);

    const auto bare = latestDiagnostic({event(1202, 5000)});
    CHECK(bare && !bare->passed && !bare->badPages);
}

TEST_CASE("memory diagnostic: only the newest run counts") {
    // An old failure, then a newer pass: the newest run decides.
    const auto r = latestDiagnostic({event(1202, 1000), event(1102, 1000, {{L"NumBadPages", L"7"}}), event(1201, 900000000),
                                     event(1101, 900000000, {{L"NumBadPages", L"0"}})});
    CHECK(r && r->passed && r->timeUnixMs == 900000000 && r->badPages == 0);
    events::EventRecord other = event(1201, 2000000000);
    other.provider = L"Something-Else";
    CHECK(latestDiagnostic({other}) == std::nullopt);
}
