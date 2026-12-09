#include <fstream>
#include <sstream>

#include "core/compare/report_reader.h"
#include "core/dashboard/dashboard.h"
#include "core/lifetime/lifetime_report.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::dashboard;

namespace {

// The user's first real report (i9-9900K, Z370, 32 GB, RTX 4060 Ti, 2x Samsung 980 + USB SSD),
// sanitized: machine name, serials, LUIDs, startup entries and user paths removed.
Report realReport() {
    std::ifstream in(std::string(PCHC_SOURCE_DIR) + "/tests/fixtures/real-pc-2026-12-08.json", std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    auto r = compare::readReportJson(ss.str());
    CHECK(r.ok());
    return r ? *r : Report{};
}

const Row* row(const Dashboard& d, std::wstring_view item) {
    for (const Section& s : d.sections)
        for (const Row& r : s.rows)
            if (r.item == item) return &r;
    return nullptr;
}

const Row* rowIn(const Dashboard& d, std::size_t section, std::wstring_view item) {
    for (const Row& r : d.sections[section].rows)
        if (r.item == item) return &r;
    return nullptr;
}

Property p(std::wstring key, Value v, std::wstring unit = L"") { return Property{std::move(key), std::move(v), std::move(unit), L"test"}; }

Finding finding(std::wstring rule, Category c, Status s, std::wstring subject, std::wstring title = L"t") {
    Finding f;
    f.ruleId = std::move(rule);
    f.category = c;
    f.status = s;
    f.subject = std::move(subject);
    f.title = std::move(title);
    return f;
}

}  // namespace

TEST_CASE("dashboard: the real report's specs read like a CPU-Z summary") {
    const Report r = realReport();
    const Dashboard d = buildDashboard(r);
    CHECK(d.sections.size() == 2);
    const Row* cpu = row(d, L"Processor");
    CHECK(cpu && cpu->value == L"Intel Core i9-9900K CPU @ 3.60GHz \u00B7 8 cores / 16 threads \u00B7 3.6 GHz base");
    CHECK(cpu && cpu->target == Target::Processor);
    const Row* board = row(d, L"Motherboard");
    CHECK(board && board->value == L"Gigabyte Z370 AORUS Gaming 7 \u00B7 BIOS F7 (2018-07-05) \u00B7 Legacy BIOS");
    const Row* mem = row(d, L"Memory");
    CHECK(mem && mem->value == L"32 GB DDR4 \u00B7 4 of 4 slots \u00B7 2,400 MT/s");
    CHECK(mem && mem->health.status == Status::Possible);  // the commit peak
    const Row* gpu = row(d, L"Graphics");
    CHECK(gpu && gpu->value == L"NVIDIA GeForce RTX 4060 Ti \u00B7 8 GB \u00B7 driver 616.92 \u00B7 48 \u00B0C");
    const Row* win = row(d, L"Windows");
    CHECK(win && win->value == L"Windows 10 Pro 22H2 \u00B7 build 19045.6466 \u00B7 installed 2023-07-14 (UTC)");
    CHECK(win && win->health.status == Status::Possible);  // pending restart
    const Row* net = row(d, L"Network");
    CHECK(net && net->value == L"Killer E2500 Gigabit Ethernet Controller (Ethernet)");
    const Row* stab = row(d, L"Stability");
    CHECK(stab && stab->health.status == Status::Confirmed);
    CHECK(stab && stab->health.word == L"Problem");
    // "No driver is installed" alone does not say for which device.
    const Row* cfg = row(d, L"Settings and drivers");
    CHECK(cfg && cfg->value == L"Synthetic Gamepad: No driver is installed (+3 more)");
}

TEST_CASE("dashboard: disks take their own findings, their NVMe link and their volumes") {
    const Report r = realReport();
    const Dashboard d = buildDashboard(r);
    const Row* d0 = rowIn(d, 0, L"Disk 0");
    CHECK(d0 && d0->value.find(L"1000 GB NVMe \u00B7 3 % worn \u00B7 41 \u00B0C") != std::wstring::npos);
    CHECK(d0 && d0->health.status == Status::Ok && d0->health.word == L"Good");
    CHECK(d0 && d0->health.findings.size() == 6);  // 5 NVMe checks + Volume D: free space
    const Row* d1 = rowIn(d, 0, L"Disk 1");
    CHECK(d1 && d1->health.findings.size() == 6);  // 5 NVMe checks + Volume C: free space
    // The USB SSD: no SMART without admin, so not verified (with the reason as the source), never "Good".
    const Row* d2 = rowIn(d, 0, L"Disk 2");
    CHECK(d2 && d2->health.status == Status::Unavailable);
    CHECK(d2 && d2->value.starts_with(L"Model not reported"));
}

TEST_CASE("dashboard: lifetime section uses real counters and says what kind each figure is") {
    const Report r = realReport();
    const Dashboard d = buildDashboard(r);
    const Row* up = rowIn(d, 1, L"Uptime");
    CHECK(up && up->value == L"4 d 6 h 35 min \u00B7 since 2026-12-04 15:24:36 UTC");
    CHECK(up && up->health.word == L"Counter");
    const Row* fast = rowIn(d, 1, L"Fast Startup");
    CHECK(fast && fast->value.starts_with(L"On:"));
    const Row* inst = rowIn(d, 1, L"Windows installed");
    CHECK(inst && inst->value == L"2023-07-14 (UTC) \u00B7 3.4 years ago");
    bool disk0 = false;
    for (const Row& x : d.sections[1].rows)
        if (x.item.starts_with(L"Disk 0")) {
            disk0 = true;
            CHECK(x.value == L"15,711 h powered on (1.8 years) \u00B7 986 power cycles \u00B7 75 unsafe shutdowns \u00B7 35.0 TB written");
            CHECK(x.health.word == L"Drive counter");
        }
    CHECK(disk0);
    // This report predates the lifetime collector: no history row, nothing made up.
    CHECK(!rowIn(d, 1, L"Power-on history"));
}

TEST_CASE("dashboard: lifetime collector output becomes history and estimate rows") {
    Report r;
    r.finishedUnixMs = 1'796'767'203'223;
    r.components.push_back({lifetime::kHistoryId, Category::System, L"Power-on history",
                            {p(L"lifetime.log_since", std::wstring(L"2026-09-10 00:00:00 UTC")), p(L"lifetime.log_days", 89.9),
                             p(L"lifetime.awake_h", 812.46, L"h"), p(L"lifetime.awake_per_day_h", 9.0, L"h"),
                             p(L"lifetime.boots", std::int64_t{120}), p(L"lifetime.resumes", std::int64_t{41})}});
    r.components.push_back({L"lifetime/gpu/0", Category::Graphics, L"NVIDIA GeForce RTX 4060 Ti",
                            {p(L"lifetime.device_first_installed", std::wstring(L"2024-03-02")),
                             p(L"lifetime.gpu_on_hours_estimate", 812.4, L"h"), p(L"lifetime.estimate_from", std::wstring(L"2026-09-10"))}});
    r.components.push_back({L"lifetime/monitor/0", Category::System, L"LG ULTRAGEAR",
                            {p(L"lifetime.monitor_made", std::wstring(L"week 23 of 2019")),
                             p(L"lifetime.device_first_installed", std::wstring(L"2023-07-14"))}});
    const Dashboard d = buildDashboard(r);
    const Row* h = rowIn(d, 1, L"Power-on history");
    CHECK(h && h->value == L"at least 812 h awake since 2026-09-10 (90 days, 9.0 h/day) \u00B7 120 starts \u00B7 41 resumes");
    CHECK(h && h->health.word == L"Event log (minimum)");
    const Row* g = rowIn(d, 1, L"NVIDIA GeForce RTX 4060 Ti");
    CHECK(g && g->value == L"at least 812 h on since 2026-09-10 \u00B7 installed 2024-03-02");
    CHECK(g && g->health.word == L"Estimate" && g->source.starts_with(L"Estimate:"));
    const Row* m = rowIn(d, 1, L"LG ULTRAGEAR");
    CHECK(m && m->value == L"made week 23 of 2019 \u00B7 first connected 2023-07-14");

    r.components[0].properties = {p(L"lifetime.awake_h", Unavailable{L"The System event log could not be read: Access is denied"}, L"h")};
    r.components[1].properties = {p(L"lifetime.gpu_on_hours_estimate", Unavailable{L"No power-on history"}, L"h")};
    const Dashboard d2 = buildDashboard(r);
    const Row* h2 = rowIn(d2, 1, L"Power-on history");
    CHECK(h2 && h2->health.status == Status::Unavailable && h2->value.find(L"Access is denied") != std::wstring::npos);
    const Row* g2 = rowIn(d2, 1, L"NVIDIA GeForce RTX 4060 Ti");
    CHECK(g2 && g2->health.status == Status::Unavailable && g2->value == L"No power-on history");
}

TEST_CASE("dashboard: health words, empty reports and details text") {
    Report r;
    r.findings = {finding(L"cpu.a", Category::Processor, Status::Ok, L"x"), finding(L"cpu.b", Category::Processor, Status::Unavailable, L"x"),
                  finding(L"cpu.c", Category::Processor, Status::Possible, L"x", L"Hot"), finding(L"cpu.d", Category::Processor, Status::Possible, L"x")};
    CHECK(healthFrom(r, {}).word == L"Not checked");
    CHECK(healthFrom(r, {1}).word == L"Not verified");
    CHECK(healthFrom(r, {0, 1}).word == L"Good (1 not verified)");
    CHECK(healthFrom(r, {0, 1}).status == Status::Ok);
    const Health two = healthFrom(r, {0, 2, 3});
    CHECK(two.word == L"2 possible problems" && two.status == Status::Possible);
    CHECK(two.findings.front() == 2);  // most severe first, stable

    const Dashboard empty = buildDashboard(Report{});
    const Row* cpu = row(empty, L"Processor");
    CHECK(cpu && cpu->health.word == L"Not checked" && cpu->value == L"Name not read");
    CHECK(row(empty, L"Graphics") && row(empty, L"Graphics")->value == L"No graphics adapter in this report");
    CHECK(rowIn(empty, 1, L"Uptime") && rowIn(empty, 1, L"Uptime")->health.status == Status::Unavailable);

    const Dashboard full = buildDashboard(r);
    const std::wstring text = describeRow(r, *row(full, L"Processor"));
    CHECK(text.find(L"Status: 2 possible problems") != std::wstring::npos);
    CHECK(text.find(L"[Possible problem] Hot") != std::wstring::npos);
    CHECK(text.find(L"open the Processor page") != std::wstring::npos);
    CHECK(groupThousands(15711) == L"15,711");
    CHECK(groupThousands(999) == L"999");
    CHECK(groupThousands(-1234567) == L"-1,234,567");
}
