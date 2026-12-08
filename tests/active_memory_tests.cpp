#include <vector>

#include "core/active/memory_patterns.h"
#include "test_support.h"

using namespace pchc::active;

TEST_CASE("active memory: every pattern verifies cleanly after a fill, across block boundaries") {
    std::vector<std::uint64_t> buf(4096);
    for (const PatternPass& pass : standardPasses(42)) {
        fillBlock(pass, std::span(buf).first(1000), 0);
        fillBlock(pass, std::span(buf).subspan(1000), 1000);
        std::vector<Mismatch> samples;
        CHECK(verifyBlock(pass, std::span<const std::uint64_t>(buf).first(3000), 0, samples, 8) == 0);
        CHECK(verifyBlock(pass, std::span<const std::uint64_t>(buf).subspan(3000), 3000, samples, 8) == 0);
        CHECK(samples.empty());
    }
}

TEST_CASE("active memory: a flipped bit is found with its address and values") {
    std::vector<std::uint64_t> buf(512);
    const PatternPass pass{Pattern::Random, 7};
    fillBlock(pass, buf, 0);
    const std::uint64_t want = buf[100];
    buf[100] ^= 1ull << 17;
    buf[300] = ~buf[300];
    std::vector<Mismatch> samples;
    CHECK(verifyBlock(pass, buf, 0, samples, 1) == 2);
    CHECK(samples.size() == 1);
    CHECK(samples[0].index == 100);
    CHECK(samples[0].expected == want);
    CHECK((samples[0].expected ^ samples[0].actual) == (1ull << 17));
    CHECK(samples[0].address == reinterpret_cast<std::uintptr_t>(&buf[100]));
    CHECK(describeMismatch(samples[0]).find(L"0x0000000000020000") != std::wstring::npos);
}

TEST_CASE("active memory: patterns have the documented shapes") {
    std::vector<std::uint64_t> buf(130);
    fillBlock({Pattern::WalkingOnes, 0}, buf, 0);
    CHECK(buf[0] == 1 && buf[63] == (1ull << 63) && buf[64] == 1);
    fillBlock({Pattern::WalkingZeros, 0}, buf, 0);
    CHECK(buf[1] == ~2ull);
    fillBlock({Pattern::AddressInAddress, 0}, buf, 0);
    CHECK(buf[5] == reinterpret_cast<std::uintptr_t>(&buf[5]));
    fillBlock({Pattern::AddressComplement, 0}, buf, 0);
    CHECK(buf[5] == ~static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(&buf[5])));
    const auto passes = standardPasses(1);
    CHECK(passes.size() == 6);
    CHECK(passes[4].seed != passes[5].seed);
}

TEST_CASE("active memory: size cap is min(half of available, 4 GiB) with 1 GiB headroom") {
    constexpr std::uint64_t GiB = 1024 * kMiB;
    CHECK(memoryTestBytes(16 * GiB) == 4 * GiB);
    CHECK(memoryTestBytes(6 * GiB) == 3 * GiB);
    CHECK(memoryTestBytes(GiB + GiB / 2) == GiB / 2);       // Headroom wins over the half.
    CHECK(memoryTestBytes(GiB + 32 * kMiB) == 0);            // Under the 64 MiB minimum.
    CHECK(memoryTestBytes(GiB) == 0);
    CHECK(memoryTestBytes(0) == 0);
    CHECK(memoryTestBytes(3 * GiB + 12345) % kMiB == 0);
}
