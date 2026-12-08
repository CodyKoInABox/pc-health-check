#include "core/os/cbs_log.h"

#include <cwctype>

#include "core/cim.h"
#include "core/text.h"

namespace pchc::os {
namespace {

// sfc writes [SR] lines every few seconds while it runs; a quiet hour means a new run.
constexpr std::int64_t kRunGapSeconds = 60 * 60;

bool digits(std::wstring_view s, std::size_t at, std::size_t n) {
    if (s.size() < at + n) return false;
    for (std::size_t i = at; i < at + n; ++i)
        if (!std::iswdigit(s[i])) return false;
    return true;
}

// "2026-11-30 14:02:11, Info  CSI ..." -> seconds since 1970 of the local time, plus the text.
std::optional<std::int64_t> lineTime(std::wstring_view line) {
    if (!digits(line, 0, 4) || line[4] != L'-' || !digits(line, 5, 2) || line[7] != L'-' || !digits(line, 8, 2) ||
        line[10] != L' ' || !digits(line, 11, 2) || line[13] != L':' || !digits(line, 14, 2) || line[16] != L':' ||
        !digits(line, 17, 2))
        return std::nullopt;
    auto n = [&](std::size_t at, std::size_t len) { return static_cast<int>(*parseInt64(line.substr(at, len))); };
    const int month = n(5, 2), day = n(8, 2);
    if (month < 1 || month > 12 || day < 1 || day > 31) return std::nullopt;
    return daysFromCivil(n(0, 4), month, day) * 86400 + n(11, 2) * 3600 + n(14, 2) * 60 + n(17, 2);
}

bool contains(std::wstring_view s, std::wstring_view what) { return s.find(what) != std::wstring_view::npos; }

// "Total Detected Corruption:\t3" -> 3
std::optional<std::int64_t> countAfterColon(std::wstring_view line) {
    const auto colon = line.find(L':');
    if (colon == std::wstring_view::npos) return std::nullopt;
    return parseInt64(trim(line.substr(colon + 1)));
}

}  // namespace

CbsLogSummary parseCbsLog(std::wstring_view text) {
    CbsLogSummary out;
    std::optional<SfcRun> run;
    std::int64_t lastSrTime = 0;
    std::wstring lastStamp;
    std::optional<DismScan> pending;  // Summary block being read.

    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find(L'\n', pos);
        if (end == std::wstring_view::npos) end = text.size();
        std::wstring_view line = text.substr(pos, end - pos);
        pos = end + 1;
        if (!line.empty() && line.back() == L'\r') line.remove_suffix(1);

        const auto when = lineTime(line);
        if (when) lastStamp = std::wstring(line.substr(0, 19));

        if (when && contains(line, L"[SR]")) {
            if (!run || *when - lastSrTime > kRunGapSeconds) {
                if (run) out.lastSfc = *run;
                run = SfcRun{};
                run->started = lastStamp;
            }
            lastSrTime = *when;
            run->ended = lastStamp;
            run->completed = contains(line, L"Verify complete") || contains(line, L"Repair complete");
            if (contains(line, L"Beginning Verify and Repair transaction") || contains(line, L"Repairing corrupted file") ||
                contains(line, L"Repaired file"))
                run->verifyOnly = false;
            if (contains(line, L"Repairing corrupted file")) ++run->repaired;
            if (contains(line, L"Cannot repair member file") || contains(line, L"Could not reproject corrupted file"))
                ++run->unrepaired;
            continue;
        }

        const std::wstring_view t = trim(line);
        if (t == L"Summary:") {
            pending = DismScan{};
            pending->time = lastStamp;
        } else if (pending) {
            if (t.starts_with(L"Operation:")) pending->operation = std::wstring(trim(t.substr(10)));
            else if (t.starts_with(L"Total Detected Corruption")) pending->detected = countAfterColon(t).value_or(0);
            else if (t.starts_with(L"Total Repaired Corruption")) {
                pending->repaired = countAfterColon(t).value_or(0);
                if (!pending->operation.empty()) out.lastDism = *pending;
                pending.reset();
            } else if (when) {
                pending.reset();  // The block ended without the totals: ignore it.
            }
        }
    }
    if (run) out.lastSfc = *run;
    return out;
}

}  // namespace pchc::os
