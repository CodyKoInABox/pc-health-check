#include "core/events/stability_report.h"
#include "core/events/stability_view.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::events;

namespace {
constexpr std::int64_t kNow = 1'796'200'000'000;
constexpr std::int64_t kHour = 3'600'000;

ClassifiedEvent ev(Signal s, std::int64_t t, const wchar_t* provider, std::uint32_t id) {
    ClassifiedEvent e;
    e.signal = s;
    e.timeUnixMs = t;
    e.provider = provider;
    e.eventId = id;
    e.summary = L"Something happened";
    e.detail = L"\\Device\\Harddisk0\\DR0";
    return e;
}

Report reportFrom(const StabilityInputs& in) {
    Report r;
    r.components = buildStabilityComponents(in);
    return r;
}
}  // namespace

TEST_CASE("stability view: incidents and dumps newest first, with severity icons") {
    StabilityInputs in;
    in.nowMs = kNow;
    in.logs.push_back({L"System", std::nullopt,
                       {ev(Signal::DiskError, kNow - 5 * kHour, L"disk", 7), ev(Signal::WheaFatal, kNow - kHour, L"Microsoft-Windows-WHEA-Logger", 18)},
                       false});
    in.logs.push_back({L"Application", std::nullopt, {ev(Signal::AppCrash, kNow - 3 * kHour, L"Application Error", 1000)}, false});
    in.minidumps = DumpScan{L"C:\\Windows\\Minidump", std::nullopt,
                            {{L"C:\\Windows\\Minidump\\a.dmp", kNow - 2 * kHour, 1'572'864, 0x124u, L""}}};
    in.memoryDump = DumpScan{L"C:\\Windows\\MEMORY.DMP", std::nullopt, {}};
    const Report r = reportFrom(in);
    const auto rows = stabilityRows(r);
    CHECK(rows.size() == 4);
    if (rows.size() != 4) return;
    CHECK(rows[0].type == L"Hardware error (fatal)" && rows[0].status == Status::Confirmed && rows[0].eventId == L"18");
    CHECK(rows[1].type == L"Crash dump" && rows[1].source == L"a.dmp");
    CHECK(rows[1].details == L"Stop code 0x00000124 (WHEA_UNCORRECTABLE_ERROR), 1.5 MB");
    CHECK(rows[2].type == L"App crash" && rows[2].status == Status::Info);
    CHECK(rows[3].type == L"Disk error" && rows[3].status == Status::Possible);
    CHECK(rows[3].details == L"Something happened: \\Device\\Harddisk0\\DR0");

    const std::wstring text = describeStabilityComponent(r.components[*rows[3].component],
                                                         [](std::int64_t) { return std::wstring(L"LOCAL"); });
    CHECK(text.find(L"Time: LOCAL (") != std::wstring::npos);
    CHECK(text.find(L"Event: disk, event ID 7") != std::wstring::npos);
    CHECK(text.find(L"Log: System event log") != std::wstring::npos);
    const std::wstring dump = describeStabilityComponent(r.components[*rows[1].component],
                                                         [](std::int64_t) { return std::wstring(L"LOCAL"); });
    CHECK(dump.find(L"File: C:\\Windows\\Minidump\\a.dmp") != std::wstring::npos);
}

TEST_CASE("stability view: unreadable sources appear once each, a clean log says so") {
    StabilityInputs in;
    in.nowMs = kNow;
    in.logs.push_back({L"System", std::wstring(L"Access is denied."), {}, false});
    in.logs.push_back({L"Application", std::nullopt, {}, true});
    in.minidumps = DumpScan{L"C:\\Windows\\Minidump", std::wstring(L"Access is denied."), {}};
    const auto rows = stabilityRows(reportFrom(in));
    std::size_t notChecked = 0, notes = 0, none = 0;
    for (const StabilityRow& row : rows) {
        notChecked += row.type == L"Not checked";
        notes += row.type == L"Note";
        none += row.type == L"No events";
        CHECK(!row.timeUnixMs);
    }
    CHECK(notChecked == 2);  // System log (7 counts, one reason) + Minidump folder.
    CHECK(notes == 1);       // Application log capped.
    CHECK(none == 1);
    CHECK(rows.back().source == L"Application event log");  // Only the log that was read.

    StabilityInputs unread;
    unread.nowMs = kNow;
    unread.logs.push_back({L"System", std::wstring(L"Access is denied."), {}, false});
    unread.logs.push_back({L"Application", std::wstring(L"Access is denied."), {}, false});
    for (const StabilityRow& row : stabilityRows(reportFrom(unread))) CHECK(row.type != L"No events");

    StabilityInputs clean;
    clean.nowMs = kNow;
    clean.logs.push_back({L"System", std::nullopt, {}, false});
    const auto cleanRows = stabilityRows(reportFrom(clean));
    CHECK(cleanRows.size() == 1 && cleanRows[0].status == Status::Ok);
    CHECK(cleanRows[0].source == L"System event log");
    CHECK(stabilityRows(Report{}).empty());  // Not scanned: nothing claimed.
}

TEST_CASE("file sizes") {
    CHECK(formatFileSize(512) == L"0.5 KB");
    CHECK(formatFileSize(1'572'864) == L"1.5 MB");
    CHECK(formatFileSize(3'221'225'472ull) == L"3 GB");
}
