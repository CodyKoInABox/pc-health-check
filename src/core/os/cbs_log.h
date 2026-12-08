// Reads what the last System File Checker (sfc) run and the last DISM component store scan
// wrote to C:\Windows\Logs\CBS\CBS.log. Only results of runs that already happened; this
// program never starts sfc or DISM. Pure.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace pchc::os {

// One sfc run (/scannow or /verifyonly): its "[SR]" lines, split into runs by time gaps.
struct SfcRun {
    std::wstring started, ended;  // Local time as CBS.log writes it, "2026-11-30 14:02:11".
    bool completed = false;       // The last line of the run is "Verify complete" / "Repair complete".
    bool verifyOnly = true;       // No repair transaction was seen.
    std::int64_t repaired = 0;    // "Repairing corrupted file" / "Repaired file" lines.
    std::int64_t unrepaired = 0;  // "Cannot repair member file" / "Could not reproject" lines.
};

// The summary DISM writes after /ScanHealth or /RestoreHealth (and Windows' own servicing
// checks) "Checking System Update Readiness" ... "Total Detected Corruption: n".
struct DismScan {
    std::wstring time;       // Last timestamp before the summary, local time.
    std::wstring operation;  // "Detect only" or "Detect and Repair".
    std::int64_t detected = 0, repaired = 0;
    bool corruptNow() const { return detected > repaired; }
};

struct CbsLogSummary {
    std::optional<SfcRun> lastSfc;
    std::optional<DismScan> lastDism;
};

// `text` is the (tail of the) log; a partial first line is fine.
CbsLogSummary parseCbsLog(std::wstring_view text);

}  // namespace pchc::os
