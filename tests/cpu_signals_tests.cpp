#include "core/cpu/signals.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::cpu;

namespace {
PerfSample sample(double perf, double limit, double freq, double busy) {
    return PerfSample{perf, limit, freq, busy};
}
const Result<double> kNoCounter = Result<double>::fail(L"counter not found");
}  // namespace

TEST_CASE("perf: averages, effective clock and an unlimited processor") {
    const auto s = summarizePerf({sample(110, 100, 3700, 10), sample(120, 100, 3700, 20), sample(100, 100, 3700, 0)});
    CHECK(s.samples == 3);
    CHECK(*s.busyPct == 10.0);
    CHECK(*s.effectiveMHz == 4070.0);  // 3700 x 1.10 on average.
    CHECK(*s.limitMinPct == 100.0 && *s.limited == false);
}

TEST_CASE("perf: limited only when at least half the samples are below 100 %") {
    CHECK(*summarizePerf({sample(80, 70, 3000, 5), sample(80, 100, 3000, 5), sample(80, 100, 3000, 5)}).limited == false);
    const auto limited = summarizePerf({sample(60, 60, 3000, 5), sample(60, 60, 3000, 5), sample(90, 100, 3000, 5)});
    CHECK(*limited.limited == true && *limited.limitMinPct == 60.0);
    CHECK(*summarizePerf({sample(60, 99, 3000, 5), sample(90, 100, 3000, 5)}).limited == true);  // 1 of 2 = half.
}

TEST_CASE("perf: missing counters are unavailable with the reason, not zero") {
    const auto s = summarizePerf({PerfSample{kNoCounter, kNoCounter, kNoCounter, 12.0}});
    CHECK(*s.busyPct == 12.0);
    CHECK(!s.effectiveMHz && s.effectiveMHz.error() == L"counter not found");
    CHECK(!s.limited && !s.limitMinPct && s.limited.error() == L"counter not found");
    const auto none = summarizePerf({});
    CHECK(!none.busyPct && none.samples == 0);
}

TEST_CASE("microcode: Intel high dword, AMD low dword, unknown vendor and zero rejected") {
    const std::vector<std::uint8_t> intel{0, 0, 0, 0, 0xF4, 0, 0, 0};
    CHECK(*microcodeRevision(intel, L"GenuineIntel") == L"0xF4");
    const std::vector<std::uint8_t> amd{0x0E, 0x12, 0x20, 0x0A, 0, 0, 0, 0};
    const auto a = microcodeRevision(amd, L"AuthenticAMD");
    CHECK(a && *a == L"0xA20120E");
    CHECK(!microcodeRevision(intel, L"CentaurHauls"));
    CHECK(!microcodeRevision(amd, L"GenuineIntel"));  // High dword is 0 here.
    CHECK(!microcodeRevision(std::vector<std::uint8_t>{1, 2, 3}, L"GenuineIntel"));
}

TEST_CASE("ACPI zone: tenths of Kelvin to Celsius, implausible values rejected") {
    CHECK(*acpiZoneCelsius(3132) == 40.1);
    CHECK(!acpiZoneCelsius(2732));  // 0 C
    CHECK(!acpiZoneCelsius(0));
    CHECK(!acpiZoneCelsius(4000));  // 126.9 C
    CHECK(acpiZoneCelsius(2732).error().find(L"not plausible") != std::wstring::npos);
}
