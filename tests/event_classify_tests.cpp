#include "core/events/classify.h"
#include "event_fixtures.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::events;

namespace {
std::optional<ClassifiedEvent> of(const std::wstring& xml) {
    const auto r = parseEventXml(xml);
    CHECK(r.ok());
    return r ? classify(*r) : std::nullopt;
}
constexpr const wchar_t* kT = L"2026-11-30T08:00:00.0000000Z";
}  // namespace

TEST_CASE("classify: WHEA splits fatal and corrected by level, with the error source") {
    const auto fatal = of(test::whea(kT, 18, 1, L"0"));
    CHECK(fatal && fatal->signal == Signal::WheaFatal);
    CHECK(fatal && fatal->detail == L"Error source: Machine Check Exception");
    const auto corrected = of(test::whea(kT, 17, 3, L"4"));
    CHECK(corrected && corrected->signal == Signal::WheaCorrected);
    CHECK(corrected && corrected->detail == L"Error source: PCI Express");
    const auto unknownSource = of(test::whea(kT, 19, 3, L"77"));
    CHECK(unknownSource && unknownSource->detail == L"Error source: 77");
    CHECK(!of(test::whea(kT, 46, 4, L"1")));  // Informational WHEA records are not errors.
}

TEST_CASE("classify: Kernel-Power 41 is a bug check only with a non-zero code") {
    const auto clean = of(test::kernelPower41(kT, L"0"));
    CHECK(clean && clean->signal == Signal::UnexpectedShutdown && clean->origin == Origin::KernelPower41);
    CHECK(clean && !clean->bugcheckCode);
    const auto bsod = of(test::kernelPower41(kT, L"159"));  // 159 == 0x9F
    CHECK(bsod && bsod->signal == Signal::BugCheck);
    CHECK(bsod && bsod->bugcheckCode == 0x9Fu);
    CHECK(bsod && bsod->detail == L"Stop code 0x0000009F (DRIVER_POWER_STATE_FAILURE)");
}

TEST_CASE("classify: Kernel-Power 41 says when the power button or sleep was involved") {
    // Real PC: three 41s in a month with nothing but "power loss, hang or reset" to go on.
    CHECK(of(test::kernelPower41(kT, L"0"))->detail.empty());
    const auto held = of(test::kernelPower41(kT, L"0", LR"(<Data Name='SleepInProgress'>0</Data><Data Name='PowerButtonTimestamp'>133790000000000000</Data><Data Name='LongPowerButtonPressDetected'>true</Data>)"));
    CHECK(held && held->signal == Signal::UnexpectedShutdown && held->detail == L"The power button was held down to force it off");
    const auto pressed = of(test::kernelPower41(kT, L"0", LR"(<Data Name='SleepInProgress'>0</Data><Data Name='PowerButtonTimestamp'>133790000000000000</Data><Data Name='LongPowerButtonPressDetected'>false</Data>)"));
    CHECK(pressed && pressed->detail == L"The power button was pressed just before");
    const auto sleep = of(test::kernelPower41(kT, L"0", LR"(<Data Name='SleepInProgress'>4</Data><Data Name='PowerButtonTimestamp'>0</Data>)"));
    CHECK(sleep && sleep->detail == L"It happened while going to sleep or waking up");
}

TEST_CASE("classify: BugCheck 1001 parses the stop code from param1") {
    const auto e = of(test::bugCheck1001(kT, L"0x1000007e (0xffffffffc0000005, 0xfffff80312345678, 0, 0)"));
    CHECK(e && e->signal == Signal::BugCheck && e->origin == Origin::BugCheck1001);
    CHECK(e && e->bugcheckCode == 0x7Eu);  // Extended-parameter flag folded.
    const auto noCode = of(test::bugCheck1001(kT, L"garbage"));
    CHECK(noCode && !noCode->bugcheckCode && noCode->detail.empty());
}

TEST_CASE("classify: EventLog 6008, storage, NTFS, display and application events") {
    CHECK(of(test::classic(L"EventLog", 6008, 2, kT))->signal == Signal::UnexpectedShutdown);
    const auto bad = of(test::classic(L"disk", 7, 2, kT));
    CHECK(bad && bad->signal == Signal::DiskError && bad->detail == L"\\Device\\Harddisk1\\DR1");
    CHECK(of(test::classic(L"stornvme", 11, 2, kT))->signal == Signal::DiskError);
    CHECK(of(test::classic(L"storahci", 129, 3, kT))->summary.find(L"reset") != std::wstring::npos);
    CHECK(of(test::classic(L"Disk", 153, 3, kT))->signal == Signal::DiskError);
    CHECK(!of(test::classic(L"disk", 157, 3, kT)));  // Surprise removal (USB unplug): not an error.
    CHECK(!of(test::classic(L"disk", 7, 4, kT)));
    CHECK(of(test::classic(L"Ntfs", 55, 2, kT, L"System", L"C:"))->detail == L"C:");
    CHECK(of(test::classic(L"Microsoft-Windows-Ntfs", 98, 3, kT))->signal == Signal::FsCorruption);
    CHECK(!of(test::classic(L"Microsoft-Windows-Ntfs", 98, 4, kT)));  // "Volume is healthy".
    CHECK(of(test::classic(L"Display", 4101, 3, kT, L"System", L"nvlddmkm"))->detail == L"nvlddmkm");
    const auto crash = of(test::classic(L"Application Error", 1000, 2, kT, L"Application", L"game.exe"));
    CHECK(crash && crash->signal == Signal::AppCrash && crash->detail == L"game.exe");
    CHECK(of(test::classic(L"Application Hang", 1002, 2, kT, L"Application", L"app.exe"))->signal == Signal::AppHang);
    CHECK(!of(test::classic(L"Service Control Manager", 7031, 2, kT)));
}

TEST_CASE("classify: rendered message keeps only a short first line") {
    auto r = parseEventXml(test::classic(L"disk", 7, 2, kT));
    CHECK(r.ok());
    r->message = L"  The device, \\Device\\Harddisk1\\DR1, has a bad block.\r\nSecond line";
    CHECK(classify(*r)->message == L"The device, \\Device\\Harddisk1\\DR1, has a bad block.");
    r->message = std::wstring(500, L'x');
    CHECK(classify(*r)->message.size() == 240);
}

TEST_CASE("bug check names") {
    CHECK(formatBugcheck(0x124) == L"0x00000124 (WHEA_UNCORRECTABLE_ERROR)");
    CHECK(formatBugcheck(0xABCD) == L"0x0000ABCD");
    CHECK(bugcheckName(0x1000000A) == L"IRQL_NOT_LESS_OR_EQUAL");
    CHECK(bugcheckName(0xC000021A) == L"STATUS_SYSTEM_PROCESS_TERMINATED");
}

TEST_CASE("event queries: one bounded query per source, over the requested window") {
    const auto qs = eventQueries(90);
    CHECK(qs.size() == 9);
    for (const EventQuery& q : qs) {
        CHECK(q.xpath.find(L"timediff(@SystemTime) <= 7776000000") != std::wstring::npos);
        CHECK(q.xpath.rfind(L"*[System[", 0) == 0);
        int depth = 0;
        for (wchar_t c : q.xpath) depth += c == L'[' ? 1 : c == L']' ? -1 : 0;
        CHECK(depth == 0);
    }
    CHECK(qs[1].xpath == L"*[System[TimeCreated[timediff(@SystemTime) <= 7776000000] and "
                         L"Provider[@Name='Microsoft-Windows-Kernel-Power'] and (EventID=41)]]");
    CHECK(qs[4].xpath.find(L"@Name='stornvme'") != std::wstring::npos);
    CHECK(std::wstring(qs.back().channel) == L"Application");
}
