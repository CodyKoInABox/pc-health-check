#include "core/os/cbs_log.h"
#include "test_support.h"

using namespace pchc::os;

namespace {

// Shapes copied from real CBS.log files (paths shortened).
constexpr const wchar_t* kCleanScan =
    L"2026-11-02 09:00:01, Info                  CBS    TI: --- Initializing Trusted Installer ---\r\n"
    L"2026-11-02 09:00:05, Info                  CSI    00000004 [SR] Verifying 100 components\r\n"
    L"2026-11-02 09:00:05, Info                  CSI    00000005 [SR] Beginning Verify and Repair transaction\r\n"
    L"2026-11-02 09:00:09, Info                  CSI    00000007 [SR] Verify complete\r\n"
    L"2026-11-02 09:00:09, Info                  CSI    00000008 [SR] Repairing 0 components\r\n"
    L"2026-11-02 09:00:09, Info                  CSI    00000009 [SR] Beginning Verify and Repair transaction\r\n"
    L"2026-11-02 09:00:10, Info                  CSI    0000000a [SR] Repair complete\r\n";

constexpr const wchar_t* kBrokenScan =
    L"2026-11-20 21:10:00, Info                  CSI    00000004 [SR] Beginning Verify and Repair transaction\r\n"
    L"2026-11-20 21:10:30, Info                  CSI    00000010 [SR] Repairing corrupted file \\??\\C:\\WINDOWS\\System32\\a.dll from store\r\n"
    L"2026-11-20 21:10:31, Info                  CSI    00000011 [SR] Cannot repair member file [l:10]'b.dll' of Foo\r\n"
    L"2026-11-20 21:10:32, Info                  CSI    00000012 [SR] Cannot repair member file [l:10]'c.dll' of Foo\r\n"
    L"2026-11-20 21:20:00, Info                  CSI    00000013 [SR] Repair complete\r\n";

constexpr const wchar_t* kDismScan =
    L"2026-11-25 08:00:00, Info                  CBS    Exec: Processing complete. Session: 31111, Package: Foo\r\n"
    L"2026-11-25 08:04:12, Info                  CBS    Checking System Update Readiness.\r\n"
    L"\r\n"
    L"(p)\tCSI Payload Corrupt\t\t\tamd64_microsoft-windows-foo_31bf3856ad364e35\\a.dll\r\n"
    L"\r\n"
    L"Summary:\r\n"
    L"Operation: Detect only \r\n"
    L"Operation result: 0x0\r\n"
    L"Last Successful Step: Entire operation completes.\r\n"
    L"Total Detected Corruption:\t1\r\n"
    L"\tCBS Manifest Corruption:\t0\r\n"
    L"\tCSI Payload Corruption:\t1\r\n"
    L"Total Repaired Corruption:\t0\r\n"
    L"\tCBS Manifest Repaired:\t0\r\n";

}  // namespace

TEST_CASE("cbs log: clean sfc run") {
    const auto s = parseCbsLog(kCleanScan);
    CHECK(s.lastSfc.has_value());
    if (!s.lastSfc) return;
    CHECK(s.lastSfc->started == L"2026-11-02 09:00:05");
    CHECK(s.lastSfc->ended == L"2026-11-02 09:00:10");
    CHECK(s.lastSfc->completed && !s.lastSfc->verifyOnly);
    CHECK(s.lastSfc->repaired == 0 && s.lastSfc->unrepaired == 0);
    CHECK(!s.lastDism.has_value());
}

TEST_CASE("cbs log: a later run with files it could not repair replaces the earlier one") {
    const auto s = parseCbsLog(std::wstring(kCleanScan) + kBrokenScan);
    CHECK(s.lastSfc && s.lastSfc->started == L"2026-11-20 21:10:00");
    CHECK(s.lastSfc && s.lastSfc->repaired == 1 && s.lastSfc->unrepaired == 2 && s.lastSfc->completed);
}

TEST_CASE("cbs log: an interrupted run is not complete") {
    const auto s = parseCbsLog(L"2026-11-20 21:10:00, Info  CSI 00000004 [SR] Verifying 100 components\n"
                               L"2026-11-20 21:10:01, Info  CSI 00000005 [SR] Beginning Verify transaction\n");
    CHECK(s.lastSfc && !s.lastSfc->completed && s.lastSfc->verifyOnly);
}

TEST_CASE("cbs log: DISM summary block") {
    const auto s = parseCbsLog(std::wstring(kDismScan) + kCleanScan);
    CHECK(s.lastDism.has_value());
    if (!s.lastDism) return;
    CHECK(s.lastDism->time == L"2026-11-25 08:04:12");
    CHECK(s.lastDism->operation == L"Detect only");
    CHECK(s.lastDism->detected == 1 && s.lastDism->repaired == 0 && s.lastDism->corruptNow());
}

TEST_CASE("cbs log: a repaired scan is not corrupt, a truncated block is ignored") {
    const auto s = parseCbsLog(L"2026-11-26 10:00:00, Info  CBS    Checking System Update Readiness.\n"
                               L"Summary:\nOperation: Detect and Repair \nTotal Detected Corruption:\t2\n"
                               L"Total Repaired Corruption:\t2\n"
                               L"2026-11-27 10:00:00, Info  CBS    Checking System Update Readiness.\n"
                               L"Summary:\nOperation: Detect only \n"
                               L"2026-11-27 10:00:05, Info  CBS    Something else\n");
    CHECK(s.lastDism && s.lastDism->operation == L"Detect and Repair" && !s.lastDism->corruptNow());
    CHECK(s.lastDism && s.lastDism->time == L"2026-11-26 10:00:00");
}

TEST_CASE("cbs log: noise, a cut first line and no results") {
    const auto s = parseCbsLog(L"fo, Info CSI [SR] half a line\n2026-13-40 99:99:99, junk [SR]\nSummary:\n");
    CHECK(!s.lastSfc && !s.lastDism);
    CHECK(!parseCbsLog(L"").lastSfc);
}
