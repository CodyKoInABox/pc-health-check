#include "core/memory/diagnostics.h"

#include <cstdlib>
#include <cwchar>

namespace pchc::memory {
namespace {

std::optional<std::int64_t> number(const events::EventRecord& r, const wchar_t* name) {
    const std::wstring* v = r.get(name);
    if (!v || v->empty()) return std::nullopt;
    wchar_t* end = nullptr;
    const long long n = std::wcstoll(v->c_str(), &end, 10);
    if (end == v->c_str() || *end != L'\0' || n < 0) return std::nullopt;
    return static_cast<std::int64_t>(n);
}

// Detail and summary events of one run share a timestamp; allow a little slack.
constexpr std::int64_t kSameRunMs = 5000;

}  // namespace

std::wstring memoryDiagnosticsXPath() {
    return std::wstring(L"*[System[Provider[@Name='") + kMemoryDiagnosticsProvider +
           L"'] and (EventID=1101 or EventID=1102 or EventID=1201 or EventID=1202)]]";
}

std::optional<DiagnosticResult> latestDiagnostic(const std::vector<events::EventRecord>& records) {
    const events::EventRecord* newest = nullptr;
    for (const auto& r : records) {
        if (r.provider != kMemoryDiagnosticsProvider) continue;
        if (r.eventId != 1101 && r.eventId != 1102 && r.eventId != 1201 && r.eventId != 1202) continue;
        if (!newest || r.timeUnixMs > newest->timeUnixMs) newest = &r;
    }
    if (!newest) return std::nullopt;

    DiagnosticResult d;
    d.timeUnixMs = newest->timeUnixMs;
    bool failed = false, haveVerdict = false;
    for (const auto& r : records) {
        if (r.provider != kMemoryDiagnosticsProvider || std::llabs(r.timeUnixMs - newest->timeUnixMs) > kSameRunMs) continue;
        if (r.eventId == 1202 || r.eventId == 1102) failed = true;
        if (r.eventId == 1101 || r.eventId == 1102 || r.eventId == 1201 || r.eventId == 1202) haveVerdict = true;
        if (r.eventId == 1101 || r.eventId == 1102) {
            if (const auto n = number(r, L"NumBadPages")) d.badPages = n;
            if (const auto n = number(r, L"NumPagesUnTested")) d.untestedPages = n;
            if (const std::wstring* c = r.get(L"CompletionType"); c && *c == L"Fail") failed = true;
        }
    }
    d.passed = haveVerdict && !failed && d.badPages.value_or(0) == 0;
    if (d.badPages && *d.badPages > 0) d.passed = false;
    return d;
}

}  // namespace pchc::memory
