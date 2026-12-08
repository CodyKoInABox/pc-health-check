// Parser for the GetLogicalProcessorInformationEx(RelationAll) buffer. Pure and portable: the
// record layout is fixed by the Windows ABI (winnt.h, SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX),
// the offsets below are asserted against the real headers in platform/cpu.cpp, so the parser is
// unit-tested on Linux with synthetic buffers and checked on real Windows by the smoke test.
#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "core/result.h"

namespace pchc::cpu {

namespace lpi {
// LOGICAL_PROCESSOR_RELATIONSHIP values.
constexpr std::uint32_t kRelationProcessorCore = 0, kRelationNumaNode = 1, kRelationCache = 2,
                        kRelationProcessorPackage = 3;
// Byte offsets within one record (x64 and x86 share them: KAFFINITY padding keeps GroupMask 8-aligned).
constexpr std::size_t kHeaderSize = 8;            // DWORD Relationship; DWORD Size
constexpr std::size_t kProcessorFlags = 8;         // BYTE Flags (LTP_PC_SMT = 1)
constexpr std::size_t kProcessorEfficiency = 9;    // BYTE EfficiencyClass
constexpr std::size_t kProcessorGroupCount = 30;   // WORD GroupCount
constexpr std::size_t kProcessorGroupMask = 32;    // GROUP_AFFINITY[GroupCount]
constexpr std::size_t kCacheLevel = 8, kCacheAssociativity = 9, kCacheLineSize = 10, kCacheSize = 12, kCacheType = 16;
constexpr std::size_t kCacheGroupCount = 38;       // WORD (Windows 10 20H2+; older: reserved = 0)
constexpr std::size_t kGroupAffinitySize = 16;     // KAFFINITY Mask (8 on x64); WORD Group; WORD Reserved[3]
}  // namespace lpi

enum class CacheType { Unified, Instruction, Data, Trace, Unknown };

struct CacheGroup {
    unsigned level = 0;
    CacheType type = CacheType::Unknown;
    std::uint32_t sizeBytes = 0;
    std::uint32_t lineBytes = 0;
    unsigned associativity = 0;  // 0xFF = fully associative
    unsigned instances = 0;      // How many such caches exist.
};

struct Topology {
    unsigned packages = 0, cores = 0, logical = 0, numaNodes = 0;
    unsigned performanceCores = 0, efficientCores = 0;  // Only for hybrid CPUs (more than one efficiency class).
    bool smt = false;                                   // Some core runs more than one thread.
    std::vector<CacheGroup> caches;                     // Sorted by level, then data/instruction/unified.
};

// `affinityBytes` is sizeof(KAFFINITY) of the process that produced the buffer (8 on x64, 4 on x86).
Result<Topology> parseTopology(std::span<const std::uint8_t> buffer, std::size_t affinityBytes = 8);

// "L1 data", "L2", "L3"...
std::wstring cacheName(const CacheGroup& c);
// "8 × 48 KB", "1 × 30 MB".
std::wstring describeCache(const CacheGroup& c);

}  // namespace pchc::cpu
