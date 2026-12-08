// Deterministic CPU workload for the opt-in sustained-load test.
//
// One work unit mixes a 64-bit integer chain (xorshift + multiply) with a dependent chain of
// IEEE 754 double additions, multiplications, divisions and square roots. Every one of those
// operations is exactly specified (correctly rounded), and the build uses no fast-math or FMA
// contraction, so the result is the same bit pattern on every x86-64 CPU and compiler. The test
// compares each unit with the answer compiled into the program: any difference is a
// computation error made by this processor under load (confirmed instability).
//
// A unit takes on the order of 10 ms on a current desktop core, so workers notice a cancel
// request quickly.
#pragma once

#include <cstdint>
#include <string>

namespace pchc::active {

struct WorkAnswer {
    std::uint64_t integer = 0;
    std::uint64_t floating = 0;  // Bit pattern of the double result.
    friend bool operator==(const WorkAnswer&, const WorkAnswer&) = default;
};

// Seeds 0 .. kWorkSeedCount - 1 have known answers.
inline constexpr std::uint32_t kWorkSeedCount = 32;

// Computes one unit. `seed` must be below kWorkSeedCount.
WorkAnswer computeWorkUnit(std::uint32_t seed);

// The answer computed when the program was written (see tests/active_workload_tests.cpp).
WorkAnswer knownAnswer(std::uint32_t seed);

// "unit 7: integer 0x..., expected 0x...; floating point 0x..., expected 0x...".
std::wstring describeWorkMismatch(std::uint32_t seed, const WorkAnswer& got);

}  // namespace pchc::active
