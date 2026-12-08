#include "core/active/workload.h"
#include "test_support.h"

using namespace pchc::active;

TEST_CASE("active cpu workload: every unit matches its compiled-in known answer") {
    for (std::uint32_t seed = 0; seed < kWorkSeedCount; ++seed) CHECK(computeWorkUnit(seed) == knownAnswer(seed));
}

TEST_CASE("active cpu workload: units differ per seed, so a stuck worker cannot pass") {
    for (std::uint32_t seed = 1; seed < kWorkSeedCount; ++seed) {
        CHECK(knownAnswer(seed).integer != knownAnswer(seed - 1).integer);
        CHECK(knownAnswer(seed).floating != knownAnswer(seed - 1).floating);
    }
}

TEST_CASE("active cpu workload: a wrong result is described with both values") {
    WorkAnswer bad = knownAnswer(3);
    bad.floating ^= 1;
    CHECK(bad != knownAnswer(3));
    const std::wstring d = describeWorkMismatch(3, bad);
    CHECK(d.find(L"unit 3:") == 0);
    CHECK(d.find(L"floating-point result") != std::wstring::npos);
    CHECK(d.find(L"integer") == std::wstring::npos);
}
