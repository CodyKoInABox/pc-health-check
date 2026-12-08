#include "core/active/workload.h"

#include <cmath>
#include <cstring>

#include "core/text.h"

namespace pchc::active {
namespace {

constexpr std::uint32_t kIntegerSteps = 1u << 21;
constexpr std::uint32_t kFloatSteps = 1u << 18;

std::uint64_t splitmix(std::uint64_t x) {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

// Answers computed with this code (GCC and MSVC, x86-64); tests/active_workload_tests.cpp
// recomputes every one, so a change to the workload without new answers fails the build.
constexpr WorkAnswer kKnown[kWorkSeedCount] = {
#include "core/active/workload_answers.inc"
};

}  // namespace

WorkAnswer computeWorkUnit(std::uint32_t seed) {
    std::uint64_t x = splitmix(seed) | 1u;
    std::uint64_t acc = 0;
    for (std::uint32_t i = 0; i < kIntegerSteps; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        acc = (acc ^ (x * 0x2545F4914F6CDD1Dull)) + (acc >> 29) + i;
    }

    double a = 1.0 + static_cast<double>(seed) / 64.0;
    double s = 0.0;
    for (std::uint32_t i = 0; i < kFloatSteps; ++i) {
        a = a * 1.0000001192092896 + 1e-9;
        if (a > 2.0) a = a * 0.5;
        s = s + std::sqrt(a) / (1.0 + a);
    }
    WorkAnswer r;
    r.integer = acc;
    std::memcpy(&r.floating, &s, sizeof s);
    return r;
}

WorkAnswer knownAnswer(std::uint32_t seed) { return seed < kWorkSeedCount ? kKnown[seed] : WorkAnswer{}; }

std::wstring describeWorkMismatch(std::uint32_t seed, const WorkAnswer& got) {
    const WorkAnswer want = knownAnswer(seed);
    std::wstring s = L"unit " + std::to_wstring(seed) + L":";
    if (got.integer != want.integer)
        s += L" integer result " + hex(got.integer, 16) + L", expected " + hex(want.integer, 16) + L";";
    if (got.floating != want.floating)
        s += L" floating-point result " + hex(got.floating, 16) + L", expected " + hex(want.floating, 16) + L";";
    if (s.back() == L';') s.pop_back();
    return s;
}

}  // namespace pchc::active
