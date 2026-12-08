// Pattern generators and verifiers for the opt-in user-space memory test, plus how much
// memory the test may take.
//
// The test can only reach memory Windows gives this program: memory in use by Windows, drivers
// or other programs is never tested, and the program cannot choose physical addresses. It is a
// quick check, not a replacement for Windows Memory Diagnostic or MemTest86 (which run before
// Windows starts and test nearly all memory). Any mismatch is still a real error: a value
// written to memory came back different.
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace pchc::active {

enum class Pattern : std::uint8_t {
    WalkingOnes,        // One set bit, moving one position per word.
    WalkingZeros,       // One clear bit, moving one position per word.
    AddressInAddress,   // Each word holds its own address (finds address-line faults).
    AddressComplement,  // Each word holds the complement of its address.
    Random,             // Pseudo-random words from a seed (data-dependent faults).
};

std::wstring_view patternName(Pattern p) noexcept;

struct PatternPass {
    Pattern pattern = Pattern::WalkingOnes;
    std::uint64_t seed = 0;  // Random only.
};

// The passes the test runs, in order. Two random passes with different seeds.
std::vector<PatternPass> standardPasses(std::uint64_t randomSeed);

// Value word `index` (from the start of the test buffer) at `address` must hold.
std::uint64_t expectedWord(const PatternPass& pass, std::uint64_t index, std::uintptr_t address) noexcept;

// Writes the pattern into `block`, whose first word is word `firstIndex` of the buffer.
void fillBlock(const PatternPass& pass, std::span<std::uint64_t> block, std::uint64_t firstIndex) noexcept;

struct Mismatch {
    std::uint64_t index = 0;
    std::uintptr_t address = 0;
    std::uint64_t expected = 0;
    std::uint64_t actual = 0;
};

// Number of words in `block` that differ from the pattern. Up to `maxSamples` of them are
// appended to `samples`.
std::uint64_t verifyBlock(const PatternPass& pass, std::span<const std::uint64_t> block, std::uint64_t firstIndex,
                          std::vector<Mismatch>& samples, std::size_t maxSamples);

// "word at 0x00007ff6a2c41008: wrote 0x..., read 0x... (bits 0x... differ)".
std::wstring describeMismatch(const Mismatch& m);

// Size cap: min(50 % of available physical memory, 4 GiB), always leaving at least 1 GiB of
// available memory to Windows and other programs; rounded down to whole MiB. 0 when that is
// below 64 MiB (too little to be worth testing).
inline constexpr std::uint64_t kMiB = 1024ull * 1024;
inline constexpr std::uint64_t kMemoryTestMaxBytes = 4096 * kMiB;
inline constexpr std::uint64_t kMemoryHeadroomBytes = 1024 * kMiB;
inline constexpr std::uint64_t kMemoryTestMinBytes = 64 * kMiB;
std::uint64_t memoryTestBytes(std::uint64_t availableBytes) noexcept;

}  // namespace pchc::active
