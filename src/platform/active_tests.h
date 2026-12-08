// Windows side of the opt-in active tests (docs/ACTIVE-TESTS.md). Nothing here runs unless the
// user starts a test from the Active tests window. Every runner:
//   - has a hard time limit of its own, whatever the caller asks for;
//   - polls `cancelled` at least every ~100 ms and returns within about a second of it;
//   - changes nothing on the PC. The disk test writes one temporary file in %TEMP%, opened
//     delete-on-close, and nothing else; the optional raw-volume read opens the volume with
//     GENERIC_READ only.
// Interpretation (known answers, patterns, statistics, classes) lives in core/active.
#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "core/active/active_report.h"

namespace pchc::platform {

struct TestHooks {
    std::function<bool()> cancelled;
    std::function<void(double fraction, const std::wstring& status)> progress;  // fraction 0..1
    std::function<void(const std::wstring& line)> log;
};

// All logical processors on the known-answer workload for `seconds` (clamped to
// active::kCpuMinSeconds..kCpuMaxSeconds), sampling clock, performance limit and ACPI zones once
// a second. Stops early at the zone temperature limit. Initialises COM on the calling thread.
active::CpuLoadResult runCpuLoad(double seconds, const TestHooks& hooks);

// Memory pattern test on up to active::memoryTestBytes(available) bytes (`maxBytes` lowers the
// cap further; 0 = no extra cap).
active::MemoryTestResult runMemoryTest(std::uint64_t maxBytes, const TestHooks& hooks);

struct DiskTestOptions {
    std::uint64_t fileBytes = active::kDiskDefaultFileBytes;  // Clamped to 64 MiB .. kDiskMaxFileBytes.
    bool rawVolume = false;   // Also read the start of the temp folder's volume (GENERIC_READ).
    bool elevated = false;    // Only shapes reason texts.
};
active::DiskTestResult runDiskReadTest(const DiskTestOptions& options, const TestHooks& hooks);

// For the UI: what the tests would use.
std::uint64_t availablePhysicalMemory();
unsigned logicalProcessorCount();
std::wstring tempFolder();

}  // namespace pchc::platform
