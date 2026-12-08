// The last Windows Memory Diagnostic (mdsched.exe) result, from the System event log.
//
// Provider Microsoft-Windows-MemoryDiagnostics-Results writes two events per completed run at
// the same second: 1201 (pass) + 1101 (details), or 1202 (hardware errors) + 1102 (details).
// The detail events carry UserData fields CompletionType, NumBadPages, NumPagesUnTested...
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/events/event_record.h"
#include "core/result.h"

namespace pchc::memory {

inline constexpr wchar_t kMemoryDiagnosticsProvider[] = L"Microsoft-Windows-MemoryDiagnostics-Results";

// XPath for the System log query.
std::wstring memoryDiagnosticsXPath();

struct DiagnosticResult {
    std::int64_t timeUnixMs = 0;
    bool passed = false;
    // Bad pages from the detail event. A failed run whose detail event is missing has none:
    // it is still a failure, recorded as "at least one".
    std::optional<std::int64_t> badPages;
    std::optional<std::int64_t> untestedPages;
};

// The newest run among the records (any order). nullopt when there is none.
std::optional<DiagnosticResult> latestDiagnostic(const std::vector<events::EventRecord>& records);

}  // namespace pchc::memory
