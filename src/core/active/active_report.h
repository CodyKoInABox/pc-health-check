// Results of the opt-in active tests and how they become report components.
//
// Active tests never run as part of the check-up. When the user runs one, its result is added
// to the report as a component with an id under "active/" and a name that starts with
// "Active test:", plus a run entry with an id under "active.", so every export labels it.
// The rules in core/rules/active.cpp turn the components' facts into findings.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/active/disk_class.h"
#include "core/active/load_stats.h"
#include "core/active/memory_patterns.h"
#include "core/model.h"
#include "core/result.h"

namespace pchc::active {

inline constexpr std::wstring_view kComponentPrefix = L"active/";
inline constexpr std::wstring_view kRunPrefix = L"active.";
inline constexpr std::wstring_view kRulePrefix = L"active.";
inline constexpr const wchar_t* kCpuLoadId = L"active/cpu-load";
inline constexpr const wchar_t* kMemoryId = L"active/memory-patterns";
inline constexpr const wchar_t* kDiskId = L"active/disk-read";

// Hard limits, enforced by the platform runners whatever the UI asks for.
inline constexpr double kCpuMinSeconds = 5;
inline constexpr double kCpuDefaultSeconds = 60;
inline constexpr double kCpuMaxSeconds = 300;
inline constexpr double kMemoryMaxSeconds = 600;
inline constexpr double kDiskMaxSeconds = 300;
inline constexpr double kDiskRandomSeconds = 10;
inline constexpr std::uint64_t kDiskDefaultFileBytes = 1024ull * 1024 * 1024;
inline constexpr std::uint64_t kDiskMaxFileBytes = 4096ull * 1024 * 1024;
inline constexpr std::uint32_t kDiskRandomBlockBytes = 4096;

double clampCpuSeconds(double requested) noexcept;

enum class TestEnd : std::uint8_t { Completed, Cancelled, TimeLimit, TemperatureLimit, Failed };
std::wstring_view endText(TestEnd e) noexcept;
RunOutcome endOutcome(TestEnd e) noexcept;

struct CpuLoadResult {
    TestEnd end = TestEnd::Failed;
    std::wstring failure;      // Why it could not run (Failed only).
    double plannedSeconds = 0;
    double elapsedSeconds = 0;
    unsigned threads = 0;
    std::uint64_t unitsVerified = 0;
    std::uint64_t errors = 0;
    std::vector<std::wstring> errorSamples;  // describeWorkMismatch, first few.
    std::vector<LoadSample> samples;
    Result<double> idleMHz;                  // Effective clock just before the load.
    double zoneLimitC = 0;                   // Where the guard would stop the load.
    bool zoneTripKnown = false;              // zoneLimitC comes from a firmware trip point.
};

struct MemoryTestResult {
    TestEnd end = TestEnd::Failed;
    std::wstring failure;
    double elapsedSeconds = 0;
    std::uint64_t availableBytes = 0;   // Available physical memory before the test.
    std::uint64_t testedBytes = 0;
    unsigned threads = 0;
    std::vector<std::wstring> passesDone;  // patternName of each completed pass.
    std::uint64_t wordsChecked = 0;
    std::uint64_t mismatches = 0;
    std::vector<Mismatch> samples;
};

struct DiskTestResult {
    TestEnd end = TestEnd::Failed;
    std::wstring failure;
    double elapsedSeconds = 0;
    std::wstring folder;            // Where the temporary file was created.
    std::uint64_t fileBytes = 0;
    Result<std::wstring> diskName;  // Disk the folder is on, e.g. "Disk 0: Samsung SSD 980 1TB".
    Result<std::wstring> busType;
    Result<std::wstring> mediaType;
    Result<double> seqMBps;
    Result<LatencyStats> random;
    std::optional<Result<double>> rawSeqMBps;  // Only when the raw-volume read was asked for.
    std::wstring rawVolume;                    // e.g. "\\\\.\\C:".
    bool fileDeleted = false;
};

Component cpuLoadComponent(const CpuLoadResult& r);
Component memoryTestComponent(const MemoryTestResult& r);
Component diskReadComponent(const DiskTestResult& r);

CollectorRun cpuLoadRun(const CpuLoadResult& r);
CollectorRun memoryTestRun(const MemoryTestResult& r);
CollectorRun diskReadRun(const DiskTestResult& r);

bool isActiveTestComponent(const Component& c) noexcept;
bool isActiveTestFinding(const Finding& f) noexcept;
bool isActiveTestRun(const CollectorRun& r) noexcept;

// Plain-language label for an active-test property key (the key itself when unknown).
std::wstring_view propertyLabel(std::wstring_view key) noexcept;

// Adds (or replaces, when the same test ran before) a test's component and run entry.
void mergeIntoReport(Report& report, Component component, CollectorRun run);

}  // namespace pchc::active
