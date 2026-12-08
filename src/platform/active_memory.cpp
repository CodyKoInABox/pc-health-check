// User-space memory pattern runner: fills this program's own allocation with known patterns
// on several threads, then reads it back. It cannot reach memory used by Windows or other
// programs (see core/active/memory_patterns.h for what that means for the result).
#include <atomic>
#include <memory>
#include <span>
#include <vector>

#include "core/active/memory_patterns.h"
#include "core/format.h"
#include "platform/active_common.h"
#include "platform/thread.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

using namespace active_detail;
using active::MemoryTestResult;
using active::TestEnd;

constexpr std::size_t kBlockWords = 128 * 1024;  // 1 MiB: the cancel and progress granularity.
constexpr std::size_t kMaxSamples = 16;
constexpr unsigned kMaxThreads = 8;

struct Phase {
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> wordsDone{0};
    std::atomic<std::uint64_t> mismatches{0};
    std::atomic<unsigned> running{0};
    SrwLock lock;
    std::vector<active::Mismatch> samples;
};

void runSlice(Phase& phase, const active::PatternPass& pass, bool verify, std::span<std::uint64_t> words, std::uint64_t firstIndex) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    std::vector<active::Mismatch> local;
    for (std::size_t at = 0; at < words.size() && !phase.stop.load(std::memory_order_relaxed); at += kBlockWords) {
        const auto block = words.subspan(at, std::min(kBlockWords, words.size() - at));
        if (verify) {
            const std::uint64_t bad = active::verifyBlock(pass, block, firstIndex + at, local, kMaxSamples);
            if (bad) phase.mismatches.fetch_add(bad, std::memory_order_relaxed);
        } else {
            active::fillBlock(pass, block, firstIndex + at);
        }
        phase.wordsDone.fetch_add(block.size(), std::memory_order_relaxed);
    }
    if (!local.empty()) {
        ScopedLock l(phase.lock);
        for (const auto& m : local)
            if (phase.samples.size() < kMaxSamples) phase.samples.push_back(m);
    }
    phase.running.fetch_sub(1);
}

}  // namespace

std::uint64_t availablePhysicalMemory() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    return GlobalMemoryStatusEx(&m) ? m.ullAvailPhys : 0;
}

MemoryTestResult runMemoryTest(std::uint64_t maxBytes, const TestHooks& hooks) {
    MemoryTestResult r;
    const Stopwatch clock;
    r.availableBytes = availablePhysicalMemory();
    std::uint64_t bytes = active::memoryTestBytes(r.availableBytes);
    if (maxBytes && bytes > maxBytes) bytes = maxBytes - maxBytes % active::kMiB;
    if (bytes < active::kMemoryTestMinBytes) {
        r.failure = L"only " + mb(r.availableBytes) + L" of memory is available; the test needs at least " +
                    mb(active::kMemoryHeadroomBytes + active::kMemoryTestMinBytes) + L" free so Windows keeps enough";
        say(hooks, L"Memory test not started: " + r.failure + L".");
        return r;
    }
    void* memory = nullptr;
    while (!memory && bytes >= active::kMemoryTestMinBytes) {
        memory = VirtualAlloc(nullptr, static_cast<SIZE_T>(bytes), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!memory) bytes = (bytes / 2) - (bytes / 2) % active::kMiB;
    }
    if (!memory) {
        r.failure = L"Windows could not provide the memory (VirtualAlloc: " + win32ErrorMessage(GetLastError()) + L")";
        say(hooks, L"Memory test not started: " + r.failure + L".");
        return r;
    }
    r.testedBytes = bytes;
    r.threads = std::min(kMaxThreads, std::max(1u, logicalProcessorCount()));
    const std::span<std::uint64_t> words(static_cast<std::uint64_t*>(memory), static_cast<std::size_t>(bytes / 8));
    LARGE_INTEGER seed;
    QueryPerformanceCounter(&seed);
    const auto passes = active::standardPasses(static_cast<std::uint64_t>(seed.QuadPart));
    say(hooks, L"Testing " + mb(bytes) + L" of " + mb(r.availableBytes) + L" available, on " + std::to_wstring(r.threads) +
                   L" threads, with " + std::to_wstring(passes.size()) + L" patterns.");

    const double totalWords = static_cast<double>(words.size()) * static_cast<double>(passes.size()) * 2;
    double doneWords = 0;
    r.end = TestEnd::Completed;
    for (std::size_t p = 0; p < passes.size() && r.end == TestEnd::Completed; ++p) {
        for (const bool verify : {false, true}) {
            Phase phase;
            std::vector<std::unique_ptr<Thread>> threads;
            const std::size_t slice = (words.size() / r.threads + kBlockWords - 1) / kBlockWords * kBlockWords;
            for (unsigned t = 0; t < r.threads; ++t) {
                const std::size_t from = std::min(words.size(), slice * t);
                const std::size_t count = std::min(slice, words.size() - from);
                if (count == 0) break;
                phase.running.fetch_add(1);
                auto th = std::make_unique<Thread>();
                const auto part = words.subspan(from, count);
                const active::PatternPass pass = passes[p];
                if (!th->start([&phase, pass, verify, part, from] { runSlice(phase, pass, verify, part, from); })) {
                    phase.running.fetch_sub(1);
                    phase.stop = true;
                    r.end = TestEnd::Failed;
                    r.failure = L"could not start worker threads";
                    break;
                }
                threads.push_back(std::move(th));
            }
            while (phase.running.load() > 0) {
                Sleep(50);
                if (isCancelled(hooks)) {
                    phase.stop = true;
                    if (r.end == TestEnd::Completed) r.end = TestEnd::Cancelled;
                }
                if (clock.seconds() > active::kMemoryMaxSeconds) {
                    phase.stop = true;
                    if (r.end == TestEnd::Completed) r.end = TestEnd::TimeLimit;
                }
                const double done = doneWords + static_cast<double>(phase.wordsDone.load());
                report(hooks, done / totalWords,
                       L"Memory: " + std::wstring(verify ? L"verifying " : L"writing ") + std::wstring(active::patternName(passes[p].pattern)) +
                           L" (" + std::to_wstring(p + 1) + L" of " + std::to_wstring(passes.size()) + L")");
            }
            for (auto& th : threads) th->join();
            doneWords += static_cast<double>(phase.wordsDone.load());
            if (verify) {
                r.wordsChecked += phase.wordsDone.load();
                r.mismatches += phase.mismatches.load();
                for (const auto& m : phase.samples)
                    if (r.samples.size() < kMaxSamples) r.samples.push_back(m);
                if (phase.mismatches.load())
                    say(hooks, L"MISMATCH in " + std::wstring(active::patternName(passes[p].pattern)) + L": " +
                                   std::to_wstring(phase.mismatches.load()) + L" words, first " +
                                   (phase.samples.empty() ? std::wstring(L"?") : active::describeMismatch(phase.samples.front())));
            }
            if (r.end != TestEnd::Completed) break;
            if (verify) {
                r.passesDone.emplace_back(active::patternName(passes[p].pattern));
                say(hooks, L"Pattern " + std::wstring(active::patternName(passes[p].pattern)) + L": " +
                               (phase.mismatches.load() ? L"ERRORS" : L"no errors") + L" (" + formatDecimal(clock.seconds(), 1) + L" s).");
            }
        }
    }
    VirtualFree(memory, 0, MEM_RELEASE);
    r.elapsedSeconds = clock.seconds();
    say(hooks, L"Memory test " + std::wstring(active::endText(r.end)) + L": " + std::to_wstring(r.mismatches) + L" mismatches in " +
                   std::to_wstring(r.wordsChecked) + L" words checked. Memory released.");
    report(hooks, 1, L"Memory test finished.");
    return r;
}

}  // namespace pchc::platform
