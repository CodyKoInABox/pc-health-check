#include "core/cpu/topology.h"

#include <algorithm>
#include <bit>
#include <cstring>

namespace pchc::cpu {
namespace {

template <class T>
T read(std::span<const std::uint8_t> b, std::size_t offset) {
    T v{};
    std::memcpy(&v, b.data() + offset, sizeof(T));  // Little-endian host (x86/x64/ARM64), as Windows.
    return v;
}

unsigned popcountMask(std::span<const std::uint8_t> rec, std::size_t offset, std::size_t affinityBytes) {
    return affinityBytes == 8 ? static_cast<unsigned>(std::popcount(read<std::uint64_t>(rec, offset)))
                              : static_cast<unsigned>(std::popcount(read<std::uint32_t>(rec, offset)));
}

CacheType cacheType(std::uint32_t t) {
    switch (t) {
        case 0: return CacheType::Unified;
        case 1: return CacheType::Instruction;
        case 2: return CacheType::Data;
        case 3: return CacheType::Trace;
        default: return CacheType::Unknown;
    }
}

int typeOrder(CacheType t) {
    switch (t) {
        case CacheType::Data: return 0;
        case CacheType::Instruction: return 1;
        case CacheType::Unified: return 2;
        default: return 3;
    }
}

std::wstring sizeText(std::uint32_t bytes) {
    if (bytes >= 1024u * 1024u && bytes % (1024u * 1024u) == 0) return std::to_wstring(bytes / (1024u * 1024u)) + L" MB";
    if (bytes >= 1024u * 1024u) {
        // e.g. 1.25 MB: two decimals at most, trailing zeros dropped.
        const unsigned hundredths = static_cast<unsigned>((static_cast<std::uint64_t>(bytes) * 100 + 512 * 1024) / (1024 * 1024));
        std::wstring s = std::to_wstring(hundredths / 100) + L"." + (hundredths % 100 < 10 ? L"0" : L"") + std::to_wstring(hundredths % 100);
        while (s.back() == L'0') s.pop_back();
        if (s.back() == L'.') s.pop_back();
        return s + L" MB";
    }
    if (bytes >= 1024u) return std::to_wstring(bytes / 1024u) + L" KB";
    return std::to_wstring(bytes) + L" bytes";
}

}  // namespace

Result<Topology> parseTopology(std::span<const std::uint8_t> buffer, std::size_t affinityBytes) {
    Topology t;
    std::vector<std::uint8_t> classes;
    for (std::size_t offset = 0; offset + lpi::kHeaderSize <= buffer.size();) {
        const auto relationship = read<std::uint32_t>(buffer, offset);
        const auto size = read<std::uint32_t>(buffer, offset + 4);
        if (size < lpi::kHeaderSize || offset + size > buffer.size())
            return Result<Topology>::fail(L"the processor information buffer is malformed at byte " + std::to_wstring(offset));
        const auto rec = buffer.subspan(offset, size);
        switch (relationship) {
            case lpi::kRelationProcessorCore: {
                if (size < lpi::kProcessorGroupMask) break;
                ++t.cores;
                if (rec[lpi::kProcessorFlags] & 1u) t.smt = true;
                classes.push_back(rec[lpi::kProcessorEfficiency]);
                const unsigned groups = read<std::uint16_t>(rec, lpi::kProcessorGroupCount);
                for (unsigned g = 0; g < groups; ++g) {
                    const std::size_t at = lpi::kProcessorGroupMask + g * lpi::kGroupAffinitySize;
                    if (at + affinityBytes > size) break;
                    t.logical += popcountMask(rec, at, affinityBytes);
                }
                break;
            }
            case lpi::kRelationProcessorPackage: ++t.packages; break;
            case lpi::kRelationNumaNode: ++t.numaNodes; break;
            case lpi::kRelationCache: {
                if (size < lpi::kCacheType + 4) break;
                CacheGroup c;
                c.level = rec[lpi::kCacheLevel];
                c.associativity = rec[lpi::kCacheAssociativity];
                c.lineBytes = read<std::uint16_t>(rec, lpi::kCacheLineSize);
                c.sizeBytes = read<std::uint32_t>(rec, lpi::kCacheSize);
                c.type = cacheType(read<std::uint32_t>(rec, lpi::kCacheType));
                auto same = std::find_if(t.caches.begin(), t.caches.end(), [&](const CacheGroup& g) {
                    return g.level == c.level && g.type == c.type && g.sizeBytes == c.sizeBytes;
                });
                if (same != t.caches.end()) ++same->instances;
                else {
                    c.instances = 1;
                    t.caches.push_back(c);
                }
                break;
            }
            default: break;  // Groups, dies, modules: not needed here.
        }
        offset += size;
    }
    if (t.cores == 0 || t.logical == 0) return Result<Topology>::fail(L"no processor cores were reported");
    if (!classes.empty()) {
        const auto [lo, hi] = std::minmax_element(classes.begin(), classes.end());
        if (*lo != *hi)
            for (std::uint8_t c : classes) (c == *hi ? t.performanceCores : t.efficientCores)++;
    }
    std::sort(t.caches.begin(), t.caches.end(), [](const CacheGroup& a, const CacheGroup& b) {
        if (a.level != b.level) return a.level < b.level;
        if (typeOrder(a.type) != typeOrder(b.type)) return typeOrder(a.type) < typeOrder(b.type);
        return a.sizeBytes > b.sizeBytes;
    });
    return t;
}

std::wstring cacheName(const CacheGroup& c) {
    std::wstring name = L"L" + std::to_wstring(c.level);
    if (c.type == CacheType::Data) name += L" data";
    else if (c.type == CacheType::Instruction) name += L" instruction";
    else if (c.type == CacheType::Trace) name += L" trace";
    return name;
}

std::wstring describeCache(const CacheGroup& c) { return std::to_wstring(c.instances) + L" \u00d7 " + sizeText(c.sizeBytes); }

}  // namespace pchc::cpu
