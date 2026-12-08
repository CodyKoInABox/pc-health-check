#include "core/active/memory_patterns.h"

#include <algorithm>

#include "core/text.h"

namespace pchc::active {
namespace {

std::uint64_t splitmix(std::uint64_t x) noexcept {
    x += 0x9E3779B97F4A7C15ull;
    x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ull;
    x = (x ^ (x >> 27)) * 0x94D049BB133111EBull;
    return x ^ (x >> 31);
}

}  // namespace

std::wstring_view patternName(Pattern p) noexcept {
    switch (p) {
        case Pattern::WalkingOnes: return L"walking ones";
        case Pattern::WalkingZeros: return L"walking zeros";
        case Pattern::AddressInAddress: return L"address in address";
        case Pattern::AddressComplement: return L"address complement";
        case Pattern::Random: return L"random";
    }
    return L"?";
}

std::vector<PatternPass> standardPasses(std::uint64_t randomSeed) {
    return {{Pattern::WalkingOnes, 0},       {Pattern::WalkingZeros, 0},
            {Pattern::AddressInAddress, 0},  {Pattern::AddressComplement, 0},
            {Pattern::Random, randomSeed},   {Pattern::Random, splitmix(randomSeed ^ 0x5DEECE66Dull)}};
}

std::uint64_t expectedWord(const PatternPass& pass, std::uint64_t index, std::uintptr_t address) noexcept {
    switch (pass.pattern) {
        case Pattern::WalkingOnes: return 1ull << (index & 63);
        case Pattern::WalkingZeros: return ~(1ull << (index & 63));
        case Pattern::AddressInAddress: return static_cast<std::uint64_t>(address);
        case Pattern::AddressComplement: return ~static_cast<std::uint64_t>(address);
        case Pattern::Random: return splitmix(pass.seed + index);
    }
    return 0;
}

void fillBlock(const PatternPass& pass, std::span<std::uint64_t> block, std::uint64_t firstIndex) noexcept {
    for (std::size_t i = 0; i < block.size(); ++i)
        block[i] = expectedWord(pass, firstIndex + i, reinterpret_cast<std::uintptr_t>(&block[i]));
}

std::uint64_t verifyBlock(const PatternPass& pass, std::span<const std::uint64_t> block, std::uint64_t firstIndex,
                          std::vector<Mismatch>& samples, std::size_t maxSamples) {
    std::uint64_t bad = 0;
    for (std::size_t i = 0; i < block.size(); ++i) {
        const auto address = reinterpret_cast<std::uintptr_t>(&block[i]);
        const std::uint64_t want = expectedWord(pass, firstIndex + i, address);
        const std::uint64_t got = block[i];
        if (got == want) continue;
        ++bad;
        if (samples.size() < maxSamples) samples.push_back({firstIndex + i, address, want, got});
    }
    return bad;
}

std::wstring describeMismatch(const Mismatch& m) {
    return L"word at " + hex(m.address, 16) + L": wrote " + hex(m.expected, 16) + L", read " + hex(m.actual, 16) +
           L" (bits " + hex(m.expected ^ m.actual, 16) + L" differ)";
}

std::uint64_t memoryTestBytes(std::uint64_t availableBytes) noexcept {
    if (availableBytes <= kMemoryHeadroomBytes) return 0;
    std::uint64_t bytes = std::min({availableBytes / 2, kMemoryTestMaxBytes, availableBytes - kMemoryHeadroomBytes});
    bytes -= bytes % kMiB;
    return bytes < kMemoryTestMinBytes ? 0 : bytes;
}

}  // namespace pchc::active
