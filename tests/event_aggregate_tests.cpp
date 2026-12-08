#include "core/events/aggregate.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::events;

namespace {
constexpr std::int64_t kNow = 1'800'000'000'000;
constexpr std::int64_t kMin = 60'000;

ClassifiedEvent ev(Signal s, Origin o, std::int64_t t, std::optional<std::uint32_t> code = std::nullopt) {
    ClassifiedEvent e;
    e.signal = s;
    e.origin = o;
    e.timeUnixMs = t;
    e.bugcheckCode = code;
    e.provider = o == Origin::BugCheck1001 ? L"Microsoft-Windows-WER-SystemErrorReporting"
                 : o == Origin::KernelPower41 ? L"Microsoft-Windows-Kernel-Power"
                 : o == Origin::EventLog6008  ? L"EventLog"
                                              : L"disk";
    e.eventId = o == Origin::BugCheck1001 ? 1001 : o == Origin::KernelPower41 ? 41 : o == Origin::EventLog6008 ? 6008 : 7;
    if (code) e.detail = L"Stop code";
    return e;
}
}  // namespace

TEST_CASE("aggregate: one blue screen leaves 1001 + 41 + 6008 but counts once") {
    const std::int64_t t = kNow - 2 * kDayMs;
    const Aggregate a = aggregate({ev(Signal::BugCheck, Origin::KernelPower41, t, 0x9F),
                                   ev(Signal::UnexpectedShutdown, Origin::EventLog6008, t + kMin),
                                   ev(Signal::BugCheck, Origin::BugCheck1001, t + 2 * kMin, 0x9F)},
                                  kNow);
    CHECK(a.incidents.size() == 1);
    CHECK(a.incidents[0].event.origin == Origin::BugCheck1001);
    CHECK(a.incidents[0].alsoLogged.size() == 2);
    CHECK(a.of(Signal::BugCheck).recent == 1);
    CHECK(a.of(Signal::UnexpectedShutdown).total == 0);
    CHECK(a.bugcheckCodes == std::vector<std::uint32_t>{0x9F});
}

TEST_CASE("aggregate: a 41 with a zero code next to a 1001 is the same crash; the 1001 code wins") {
    const std::int64_t t = kNow - kDayMs;
    const Aggregate a = aggregate({ev(Signal::UnexpectedShutdown, Origin::KernelPower41, t),
                                   ev(Signal::BugCheck, Origin::BugCheck1001, t + kMin)},
                                  kNow);
    CHECK(a.incidents.size() == 1);
    CHECK(a.of(Signal::BugCheck).total == 1);
    CHECK(a.of(Signal::UnexpectedShutdown).total == 0);
}

TEST_CASE("aggregate: a 1001 without a code takes it from the matching 41") {
    const std::int64_t t = kNow - kDayMs;
    const Aggregate a = aggregate({ev(Signal::BugCheck, Origin::KernelPower41, t, 0x124),
                                   ev(Signal::BugCheck, Origin::BugCheck1001, t + kMin)},
                                  kNow);
    CHECK(a.incidents.size() == 1 && a.incidents[0].event.bugcheckCode == 0x124u);
}

TEST_CASE("aggregate: power loss 41 + 6008 is one unexpected shutdown; separate boots stay separate") {
    const std::int64_t t = kNow - 3 * kDayMs;
    const Aggregate a = aggregate({ev(Signal::UnexpectedShutdown, Origin::KernelPower41, t),
                                   ev(Signal::UnexpectedShutdown, Origin::EventLog6008, t + 30'000),
                                   ev(Signal::UnexpectedShutdown, Origin::KernelPower41, t + 5 * kMin),
                                   ev(Signal::UnexpectedShutdown, Origin::EventLog6008, t + 5 * kMin + 10'000),
                                   ev(Signal::UnexpectedShutdown, Origin::EventLog6008, t + 2 * kDayMs)},
                                  kNow);
    CHECK(a.of(Signal::UnexpectedShutdown).total == 3);
    CHECK(a.incidents.size() == 3);
}

TEST_CASE("aggregate: two bug checks minutes apart (boot loop) are two incidents") {
    const std::int64_t t = kNow - kDayMs;
    const Aggregate a = aggregate({ev(Signal::BugCheck, Origin::BugCheck1001, t, 0x7E),
                                   ev(Signal::BugCheck, Origin::BugCheck1001, t + 3 * kMin, 0x7E),
                                   ev(Signal::BugCheck, Origin::BugCheck1001, t + 6 * kMin, 0x50)},
                                  kNow);
    CHECK(a.of(Signal::BugCheck).total == 3);
    CHECK((a.bugcheckCodes == std::vector<std::uint32_t>{0x7E, 0x50}));
}

TEST_CASE("aggregate: windows, first/last seen and newest-first order") {
    const Aggregate a = aggregate({ev(Signal::DiskError, Origin::Other, kNow - 100 * kDayMs),
                                   ev(Signal::DiskError, Origin::Other, kNow - 60 * kDayMs),
                                   ev(Signal::DiskError, Origin::Other, kNow - 10 * kDayMs),
                                   ev(Signal::DiskError, Origin::Other, kNow + kMin)},
                                  kNow);
    const SignalStats& s = a.of(Signal::DiskError);
    CHECK(s.total == 3);
    CHECK(s.recent == 2);
    CHECK(s.firstSeen == kNow - 60 * kDayMs);
    CHECK(s.lastSeen == kNow + kMin);
    CHECK(a.incidents.front().event.timeUnixMs == kNow + kMin);
    CHECK(a.of(Signal::GpuReset).total == 0 && !a.of(Signal::GpuReset).lastSeen);
}
