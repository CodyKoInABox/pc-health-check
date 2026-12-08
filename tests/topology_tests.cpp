#include "core/cpu/topology.h"
#include "test_support.h"

#include <cstring>

using namespace pchc;
using namespace pchc::cpu;

namespace {

struct Buffer {
    std::vector<std::uint8_t> bytes;
    std::size_t begin(std::uint32_t relationship, std::uint32_t size) {
        const std::size_t at = bytes.size();
        bytes.resize(at + size, 0);
        std::memcpy(&bytes[at], &relationship, 4);
        std::memcpy(&bytes[at + 4], &size, 4);
        return at;
    }
    template <class T>
    void put(std::size_t at, T v) { std::memcpy(&bytes[at], &v, sizeof v); }

    void core(std::uint64_t mask, std::uint8_t efficiency = 0, bool smt = false) {
        const std::size_t at = begin(lpi::kRelationProcessorCore, 48);
        bytes[at + lpi::kProcessorFlags] = smt ? 1 : 0;
        bytes[at + lpi::kProcessorEfficiency] = efficiency;
        put<std::uint16_t>(at + lpi::kProcessorGroupCount, 1);
        put<std::uint64_t>(at + lpi::kProcessorGroupMask, mask);
    }
    void cache(std::uint8_t level, std::uint32_t type, std::uint32_t size) {
        const std::size_t at = begin(lpi::kRelationCache, 56);
        bytes[at + lpi::kCacheLevel] = level;
        bytes[at + lpi::kCacheAssociativity] = 8;
        put<std::uint16_t>(at + lpi::kCacheLineSize, 64);
        put<std::uint32_t>(at + lpi::kCacheSize, size);
        put<std::uint32_t>(at + lpi::kCacheType, type);
        put<std::uint16_t>(at + lpi::kCacheGroupCount, 1);
    }
    void simple(std::uint32_t relationship) { begin(relationship, 48); }
};

}  // namespace

TEST_CASE("topology: 4 cores with SMT, caches grouped and sorted") {
    Buffer b;
    b.simple(lpi::kRelationProcessorPackage);
    for (int i = 0; i < 4; ++i) {
        b.core(0x3ull << (2 * i), 0, true);
        b.cache(1, 2, 48 * 1024);
        b.cache(1, 1, 32 * 1024);
        b.cache(2, 0, 1280 * 1024);
    }
    b.cache(3, 0, 12 * 1024 * 1024);
    b.simple(lpi::kRelationNumaNode);
    b.simple(4);  // RelationGroup: ignored.
    const auto t = parseTopology(b.bytes);
    CHECK(t.ok());
    CHECK(t->packages == 1 && t->cores == 4 && t->logical == 8 && t->numaNodes == 1 && t->smt);
    CHECK(t->performanceCores == 0 && t->efficientCores == 0);
    CHECK(t->caches.size() == 4);
    CHECK(cacheName(t->caches[0]) == L"L1 data" && describeCache(t->caches[0]) == L"4 \u00d7 48 KB");
    CHECK(cacheName(t->caches[1]) == L"L1 instruction" && t->caches[1].instances == 4);
    CHECK(cacheName(t->caches[2]) == L"L2" && describeCache(t->caches[2]) == L"4 \u00d7 1.25 MB");
    CHECK(cacheName(t->caches[3]) == L"L3" && describeCache(t->caches[3]) == L"1 \u00d7 12 MB");
    CHECK(t->caches[0].lineBytes == 64 && t->caches[0].associativity == 8);
}

TEST_CASE("topology: hybrid cores are split by efficiency class") {
    Buffer b;
    b.simple(lpi::kRelationProcessorPackage);
    for (int i = 0; i < 2; ++i) b.core(0x3ull << (2 * i), 1, true);  // P-cores, 2 threads
    for (int i = 0; i < 4; ++i) b.core(1ull << (4 + i), 0);           // E-cores, 1 thread
    const auto t = parseTopology(b.bytes);
    CHECK(t->cores == 6 && t->logical == 8 && t->performanceCores == 2 && t->efficientCores == 4);
}

TEST_CASE("topology: 32-bit affinity masks and malformed buffers") {
    Buffer b;
    const std::size_t at = b.begin(lpi::kRelationProcessorCore, 48);
    b.put<std::uint16_t>(at + lpi::kProcessorGroupCount, 1);
    b.put<std::uint32_t>(at + lpi::kProcessorGroupMask, 0x3u);
    b.put<std::uint32_t>(at + lpi::kProcessorGroupMask + 4, 0xFFFFFFFFu);  // Not part of a 4-byte mask.
    CHECK(parseTopology(b.bytes, 4)->logical == 2);

    std::vector<std::uint8_t> bad = b.bytes;
    bad[4] = 200;  // Size beyond the buffer.
    CHECK(!parseTopology(bad).ok() && parseTopology(bad).error().find(L"malformed") != std::wstring::npos);
    CHECK(!parseTopology({}).ok());
    Buffer onlyCaches;
    onlyCaches.cache(1, 2, 32768);
    CHECK(parseTopology(onlyCaches.bytes).error().find(L"no processor cores") != std::wstring::npos);
}
