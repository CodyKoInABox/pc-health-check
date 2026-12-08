#include <algorithm>
#include <cmath>
#include <string>

#include "core/compare/diff.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::compare;

namespace {

constexpr std::int64_t kDay = 86'400'000LL;
constexpr std::int64_t kT0 = 1'700'000'000'000LL;

Property prop(const wchar_t* key, Value v, const wchar_t* unit = L"") { return {key, std::move(v), unit, L"test"}; }

Report base(std::int64_t startedMs, const wchar_t* machine = L"PC") {
    Report r;
    r.toolVersion = L"1.0";
    r.machineName = machine;
    r.startedUnixMs = startedMs;
    r.finishedUnixMs = startedMs + 5000;
    return r;
}

Component disk(const wchar_t* id, const wchar_t* name, std::vector<Property> props) {
    Component c;
    c.id = id;
    c.category = Category::Storage;
    c.name = name;
    c.properties = std::move(props);
    return c;
}

Finding finding(const wchar_t* rule, Status s, const wchar_t* subject, Category cat = Category::Storage) {
    Finding f;
    f.ruleId = rule;
    f.category = cat;
    f.status = s;
    f.subject = subject;
    f.title = std::wstring(rule) + L" title";
    return f;
}

const Change* find(const Comparison& c, std::wstring_view key) {
    for (const Change& ch : c.changes)
        if (ch.key == key) return &ch;
    return nullptr;
}

bool hasWarning(const Comparison& c, std::wstring_view part) {
    return std::any_of(c.warnings.begin(), c.warnings.end(),
                       [&](const std::wstring& w) { return w.find(part) != std::wstring::npos; });
}

}  // namespace

TEST_CASE("diff: identical reports differ in nothing") {
    Report a = base(kT0), b = base(kT0 + 30 * kDay);
    for (Report* r : {&a, &b}) {
        r->components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{10}}, L"%")}));
        r->findings.push_back(finding(L"rule.a", Status::Ok, L"Disk 0"));
    }
    const Comparison c = compareReports(a, b);
    CHECK(c.changes.empty());
    CHECK(c.intervalMs && *c.intervalMs == 30 * kDay);
    CHECK(headline(c).find(L"No notable differences") != std::wstring::npos);
}

TEST_CASE("diff: findings that are new, resolved or changed severity") {
    Report a = base(kT0), b = base(kT0 + 10 * kDay);
    a.findings = {finding(L"r.fixed", Status::Confirmed, L"Disk 0"), finding(L"r.worse", Status::Possible, L"Disk 0"),
                  finding(L"r.better", Status::Confirmed, L"Disk 1"), finding(L"r.same", Status::Confirmed, L"Disk 2"),
                  finding(L"r.unverified", Status::Unavailable, L"Disk 3")};
    b.findings = {finding(L"r.worse", Status::Confirmed, L"Disk 0"), finding(L"r.better", Status::Possible, L"Disk 1"),
                  finding(L"r.same", Status::Confirmed, L"Disk 2"), finding(L"r.new", Status::Possible, L"Disk 4"),
                  finding(L"r.unverified", Status::Possible, L"Disk 3"), finding(L"r.fine", Status::Ok, L"Disk 5"),
                  finding(L"r.other", Status::Ok, L"Disk 6")};
    const Comparison c = compareReports(a, b);
    CHECK(c.summary.newProblems == 1);
    CHECK(c.summary.worsened == 2);  // Possible -> Confirmed, and Unavailable -> Possible.
    CHECK(c.summary.resolved == 1);
    CHECK(c.summary.improved == 1);
    CHECK(find(c, L"r.same") == nullptr);
    const Change* fixed = find(c, L"r.fixed");
    CHECK(fixed && fixed->group == Group::Resolved && fixed->direction == Direction::Better);
    CHECK(fixed && fixed->after == L"not in newer report");
    const Change* un = find(c, L"r.unverified");
    CHECK(un && un->kind == ChangeKind::FindingWorse && un->note.find(L"could not be verified") != std::wstring::npos);
    const Change* fine = find(c, L"r.fine");
    CHECK(fine && !fine->notable && fine->group == Group::OtherFindings);
    CHECK(headline(c).find(L"1 new problem,") != std::wstring::npos);
}

TEST_CASE("diff: a problem in a category the newer report did not check is not called resolved") {
    Report a = base(kT0), b = base(kT0 + 10 * kDay);
    a.findings = {finding(L"bat.wear", Status::Confirmed, L"Battery", Category::Battery)};
    b.findings = {finding(L"x", Status::Ok, L"Disk")};
    const Comparison c = compareReports(a, b);
    CHECK(c.summary.resolved == 0);
    const Change* ch = find(c, L"bat.wear");
    CHECK(ch && ch->group == Group::OtherFindings && !ch->notable);
    CHECK(hasWarning(c, L"has no Battery data"));
}

TEST_CASE("diff: a renumbered subject still pairs the same finding") {
    Report a = base(kT0), b = base(kT0 + kDay);
    a.findings = {finding(L"s.smart", Status::Confirmed, L"Disk 0: Foo")};
    b.findings = {finding(L"s.smart", Status::Confirmed, L"Disk 1: Foo")};
    CHECK(compareReports(a, b).changes.empty());
}

TEST_CASE("diff: wear delta, monthly rate and a labelled lifetime estimate") {
    Report a = base(kT0), b = base(kT0 + 100 * kDay);
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{10}}, L"%")}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{16}}, L"%")}));
    const Comparison c = compareReports(a, b);
    const Change* w = find(c, L"nvme.percentage_used");
    CHECK(w != nullptr);
    if (!w) return;
    CHECK(w->group == Group::Wear && w->direction == Direction::Worse && w->notable);
    CHECK(w->delta == L"+6 %");
    CHECK(w->before == L"10 %" && w->after == L"16 %");
    CHECK(w->ratePerMonth && std::fabs(*w->ratePerMonth - 6.0 / 100 * 30.4375) < 1e-9);
    CHECK(w->estimatedMonthsLeft && std::fabs(*w->estimatedMonthsLeft - 84 / (6.0 / 100 * 30.4375)) < 1e-6);
    CHECK(w->note.find(L"Estimate, not a measurement") != std::wstring::npos);
    CHECK(w->note.find(L"in 100 days") != std::wstring::npos);
    CHECK(verdict(*w) == L"Worse");
}

TEST_CASE("diff: no rate or estimate when the gap is short or the change tiny") {
    Report a = base(kT0), b = base(kT0 + 3 * kDay), longGap = base(kT0 + 200 * kDay);
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{10}}, L"%")}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{12}}, L"%")}));
    longGap.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{11}}, L"%")}));
    const Comparison cmp_s = compareReports(a, b);
    const Change* s = find(cmp_s, L"nvme.percentage_used");
    CHECK(s && !s->ratePerMonth && !s->estimatedMonthsLeft);
    CHECK(s && s->note.find(L"too short") != std::wstring::npos);
    const Comparison lg = compareReports(a, longGap);
    const Change* t = find(lg, L"nvme.percentage_used");
    CHECK(t && t->ratePerMonth && !t->estimatedMonthsLeft);  // A +1 step is within rounding: no lifetime claim.
}

TEST_CASE("diff: the interval can be unknown or zero and then no rate is invented") {
    Report a = base(0), b = base(kT0);
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{10}}, L"%")}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{40}}, L"%")}));
    const Comparison c = compareReports(a, b);
    CHECK(!c.intervalMs);
    const Change* w = find(c, L"nvme.percentage_used");
    CHECK(w && !w->ratePerMonth && !w->estimatedMonthsLeft);
    CHECK(describeInterval(c) == L"unknown");
    Report same = base(kT0);
    same.components = b.components;
    const Comparison z = compareReports(b, same);
    CHECK(!z.intervalMs && hasWarning(z, L"same start time"));
}

TEST_CASE("diff: a fact missing in one report is never zero") {
    Report a = base(kT0), b = base(kT0 + 30 * kDay);
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.media_errors", Value{std::int64_t{0}})}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0",
                                {prop(L"ata.pending_sectors", Value{std::int64_t{4}}), prop(L"nvme.percentage_used", Value{std::int64_t{3}}, L"%")}));
    const Comparison c = compareReports(a, b);
    const Change* p = find(c, L"ata.pending_sectors");
    CHECK(p && p->kind == ChangeKind::OnlyInOneReport && p->before == L"not in older report" && p->after == L"4");
    CHECK(p && !p->numericDelta && p->delta.empty() && p->direction == Direction::Neutral && !p->notable);
    const Change* m = find(c, L"nvme.media_errors");
    CHECK(m && m->before == L"0" && m->after == L"not in newer report" && !m->numericDelta);
    CHECK(c.summary.worseMetrics == 0);
}

TEST_CASE("diff: unavailable in one report and readable in the other is not a change in the PC") {
    Report a = base(kT0), b = base(kT0 + 30 * kDay);
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{Unavailable{L"Needs administrator rights"}}, L"%")}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{9}}, L"%")}));
    const Comparison cmp_ch = compareReports(a, b);
    const Change* ch = find(cmp_ch, L"nvme.percentage_used");
    CHECK(ch && ch->kind == ChangeKind::AvailabilityChanged && ch->group == Group::Coverage && !ch->notable);
    CHECK(ch && ch->before.find(L"Needs administrator rights") != std::wstring::npos && !ch->numericDelta);
}

TEST_CASE("diff: error counters, free space, temperatures and event windows") {
    Report a = base(kT0), b = base(kT0 + 30 * kDay);
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0",
                                {prop(L"ata.reallocated_sectors", Value{std::int64_t{2}}), prop(L"disk.temperature_c", Value{36.0}, L"\u00b0C")}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0",
                                {prop(L"ata.reallocated_sectors", Value{std::int64_t{9}}), prop(L"disk.temperature_c", Value{38.0}, L"\u00b0C")}));
    a.components.push_back(disk(L"storage/volume/C:\\", L"Volume C:", {prop(L"volume.free_pct", Value{40.0}, L"%")}));
    b.components.push_back(disk(L"storage/volume/C:\\", L"Volume C:", {prop(L"volume.free_pct", Value{22.5}, L"%")}));
    Component ea, eb;
    ea.id = eb.id = L"events";
    ea.category = eb.category = Category::Stability;
    ea.name = eb.name = L"Events";
    ea.properties = {prop(L"events.window_days", Value{std::int64_t{30}}, L"days"), prop(L"events.bugchecks", Value{std::int64_t{0}})};
    eb.properties = {prop(L"events.window_days", Value{std::int64_t{30}}, L"days"), prop(L"events.bugchecks", Value{std::int64_t{2}})};
    a.components.push_back(ea);
    b.components.push_back(eb);
    const Comparison c = compareReports(a, b);
    const Change* r = find(c, L"ata.reallocated_sectors");
    CHECK(r && r->direction == Direction::Worse && r->delta == L"+7" && r->notable && r->group == Group::Errors);
    const Change* t = find(c, L"disk.temperature_c");
    CHECK(t && t->direction == Direction::Neutral && !t->notable && t->delta == L"+2 \u00b0C");
    const Change* f = find(c, L"volume.free_pct");
    CHECK(f && f->direction == Direction::Worse && f->delta == L"-17.5 %" && f->notable);
    const Change* e = find(c, L"events.bugchecks");
    CHECK(e && e->direction == Direction::Worse && e->notable);

    b.components.back().properties[0].value = Value{std::int64_t{7}};  // Different counting window.
    const Comparison cmp_e2 = compareReports(a, b);
    const Change* e2 = find(cmp_e2, L"events.bugchecks");
    CHECK(e2 && e2->direction == Direction::Neutral && !e2->notable && e2->note.find(L"not comparable") != std::wstring::npos);
}

TEST_CASE("diff: counters that cannot have behaved like that are flagged, not trusted") {
    Report a = base(kT0), b = base(kT0 + 10 * kDay);
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0",
                                {prop(L"nvme.power_on_hours", Value{std::int64_t{1000}}, L"h"), prop(L"ata.reallocated_sectors", Value{std::int64_t{8}})}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0",
                                {prop(L"nvme.power_on_hours", Value{std::int64_t{1900}}, L"h"), prop(L"ata.reallocated_sectors", Value{std::int64_t{3}})}));
    const Comparison c = compareReports(a, b);
    const Change* h = find(c, L"nvme.power_on_hours");
    CHECK(h && h->notable && h->direction == Direction::Neutral && h->note.find(L"More hours than passed") != std::wstring::npos);
    const Change* r = find(c, L"ata.reallocated_sectors");
    CHECK(r && r->direction == Direction::Neutral && r->notable && r->note.find(L"went down") != std::wstring::npos);
    b.components[0].properties[0].value = Value{std::int64_t{1200}};  // 200 h in 240 h: plausible.
    const Comparison cmp_ok = compareReports(a, b);
    const Change* ok = find(cmp_ok, L"nvme.power_on_hours");
    CHECK(ok && !ok->notable && ok->group == Group::Usage && ok->note.empty());
}

TEST_CASE("diff: versions, drivers, firmware and builds are notable text changes") {
    Report a = base(kT0), b = base(kT0 + 30 * kDay);
    auto sys = [](const wchar_t* build, const wchar_t* bios, const wchar_t* drv) {
        Component c;
        c.id = L"system/os";
        c.category = Category::System;
        c.name = L"Windows";
        c.properties = {prop(L"os.build", Value{std::wstring(build)}), prop(L"bios.version", Value{std::wstring(bios)}),
                        prop(L"driver.version", Value{std::wstring(drv)}), prop(L"os.uptime", Value{std::int64_t{100}}, L"s")};
        return c;
    };
    a.components.push_back(sys(L"26100.1", L"F10", L"1.0"));
    b.components.push_back(sys(L"26100.2", L"F11", L"1.0"));
    b.components[0].properties[3].value = Value{std::int64_t{99999}};
    const Comparison c = compareReports(a, b);
    const Change* os = find(c, L"os.build");
    CHECK(os && os->group == Group::Software && os->notable && os->before == L"26100.1" && os->after == L"26100.2");
    CHECK(find(c, L"bios.version") != nullptr);
    CHECK(find(c, L"driver.version") == nullptr);
    const Change* up = find(c, L"os.uptime");
    CHECK(up && up->group == Group::Live && !up->notable);
    CHECK(c.summary.otherNotable == 2);
}

TEST_CASE("diff: hardware added and removed, matched by stable ids not list positions") {
    Report a = base(kT0), b = base(kT0 + 60 * kDay);
    a.components.push_back(disk(L"storage/disk-aaaa", L"Disk 0: Old SSD", {}));
    a.components.push_back(disk(L"storage/disk-bbbb", L"Disk 1: Kept HDD", {prop(L"disk.firmware", Value{std::wstring(L"1")})}));
    b.components.push_back(disk(L"storage/disk-bbbb", L"Disk 0: Kept HDD", {prop(L"disk.firmware", Value{std::wstring(L"1")})}));
    b.components.push_back(disk(L"storage/disk-cccc", L"Disk 1: New NVMe", {}));
    auto gpu = [](const wchar_t* id, const wchar_t* name) {
        Component c;
        c.id = id;
        c.category = Category::Graphics;
        c.name = name;
        c.properties = {prop(L"gpu.name", Value{std::wstring(name)})};
        return c;
    };
    a.components.push_back(gpu(L"gpu/0", L"NVIDIA RTX 4070"));
    b.components.push_back(gpu(L"gpu/0", L"Intel UHD"));  // The enumeration order changed...
    b.components.push_back(gpu(L"gpu/1", L"NVIDIA RTX 4070"));  // ...but the RTX is still there.
    auto dimm = [](int n, const wchar_t* slot, const wchar_t* part) {
        Component c;
        c.id = L"memory/module/" + std::to_wstring(n);
        c.category = Category::Memory;
        c.name = std::wstring(L"Module ") + slot;
        c.properties = {prop(L"memory.module_slot", Value{std::wstring(slot)}), prop(L"memory.module_part_number", Value{std::wstring(part)})};
        return c;
    };
    a.components.push_back(dimm(0, L"DIMM_A1", L"P1"));
    a.components.push_back(dimm(1, L"DIMM_B1", L"P1"));
    b.components.push_back(dimm(0, L"DIMM_B1", L"P1"));    // A1 left, so B1 moved to index 0.
    b.components.push_back(dimm(1, L"DIMM_C1", L"P2"));
    Component dev;
    dev.id = L"devices/0123456789abcdef";
    dev.category = Category::System;
    dev.name = L"USB Camera";
    b.components.push_back(dev);
    Component summary;
    summary.id = L"devices/summary";
    summary.name = L"Devices";
    a.components.push_back(summary);
    b.components.push_back(summary);

    const Comparison c = compareReports(a, b);
    int added = 0, removed = 0;
    std::wstring names;
    for (const Change& ch : c.changes) {
        if (ch.kind == ChangeKind::HardwareAdded) ++added;
        if (ch.kind == ChangeKind::HardwareRemoved) ++removed;
        if (ch.group == Group::Hardware) names += ch.subject + L"|";
    }
    CHECK(c.summary.hardwareAdded == added && c.summary.hardwareRemoved == removed);
    CHECK(added == 4);  // New NVMe, Intel UHD, DIMM_C1, USB Camera.
    CHECK(removed == 2);  // Old SSD, DIMM_A1.
    CHECK(names.find(L"Disk 1: New NVMe") != std::wstring::npos);
    CHECK(names.find(L"Disk 0: Old SSD") != std::wstring::npos);
    CHECK(names.find(L"Kept HDD") == std::wstring::npos);        // Renumbered, but the same drive.
    CHECK(names.find(L"RTX") == std::wstring::npos);             // Same card at another index.
    CHECK(names.find(L"DIMM_B1") == std::wstring::npos);
    CHECK(names.find(L"USB Camera") != std::wstring::npos);
    for (const Change& ch : c.changes)
        if (ch.kind == ChangeKind::HardwareAdded) CHECK(ch.before == L"not in older report");
}

TEST_CASE("diff: a drive seen with and without its serial number is still the same drive") {
    Report a = base(kT0), b = base(kT0 + 5 * kDay);
    a.components.push_back(disk(L"storage/disk0", L"Disk 0: X", {prop(L"disk.model", Value{std::wstring(L"X")}), prop(L"disk.capacity_gb", Value{500.1}, L"GB"),
                                                                 prop(L"nvme.percentage_used", Value{std::int64_t{4}}, L"%")}));
    b.components.push_back(disk(L"storage/disk-1234", L"Disk 0: X", {prop(L"disk.model", Value{std::wstring(L"X")}), prop(L"disk.capacity_gb", Value{500.1}, L"GB"),
                                                                    prop(L"nvme.percentage_used", Value{std::int64_t{5}}, L"%")}));
    const Comparison c = compareReports(a, b);
    CHECK(c.summary.hardwareAdded == 0 && c.summary.hardwareRemoved == 0);
    CHECK(find(c, L"nvme.percentage_used") != nullptr);
}

TEST_CASE("diff: reports are put in time order and mismatches are called out") {
    Report a = base(kT0 + 40 * kDay, L"LAPTOP"), b = base(kT0, L"DESKTOP");
    a.elevated = true;
    a.toolVersion = L"1.1";
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{12}}, L"%")}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"nvme.percentage_used", Value{std::int64_t{10}}, L"%")}));
    const Comparison c = compareReports(a, b);
    CHECK(c.swapped);
    CHECK(c.older.machine == L"DESKTOP" && c.newer.machine == L"LAPTOP");
    CHECK(hasWarning(c, L"newest first"));
    CHECK(hasWarning(c, L"different computers"));
    CHECK(hasWarning(c, L"administrator rights"));
    CHECK(hasWarning(c, L"different program versions"));
    const Change* w = find(c, L"nvme.percentage_used");
    CHECK(w && w->before == L"10 %" && w->after == L"12 %" && w->direction == Direction::Worse);
    CHECK(describeInterval(c).find(L"40 d") != std::wstring::npos);
}

TEST_CASE("diff: battery wear and capacity") {
    Report a = base(kT0), b = base(kT0 + 90 * kDay);
    auto bat = [](double wear, std::int64_t full) {
        Component c;
        c.id = L"battery/0";
        c.category = Category::Battery;
        c.name = L"Battery 0";
        c.properties = {prop(L"battery.wear_pct", Value{wear}, L"%"), prop(L"battery.full_charge_capacity_mwh", Value{full}, L"mWh"),
                        prop(L"battery.charge_pct", Value{50.0}, L"%")};
        return c;
    };
    a.components.push_back(bat(12.0, 44000));
    b.components.push_back(bat(15.0, 42700));
    b.components[0].properties[2].value = Value{97.0};
    const Comparison c = compareReports(a, b);
    const Change* w = find(c, L"battery.wear_pct");
    CHECK(w && w->direction == Direction::Worse && w->delta == L"+3 %" && w->ratePerMonth);
    CHECK(w && w->estimatedMonthsLeft == std::nullopt);  // No lifetime claim for batteries.
    const Change* cap = find(c, L"battery.full_charge_capacity_mwh");
    CHECK(cap && cap->direction == Direction::Worse && cap->delta == L"-1300 mWh");
    const Change* live = find(c, L"battery.charge_pct");
    CHECK(live && live->group == Group::Live && !live->notable);
}

TEST_CASE("diff: sorting puts problems first and notable items before minor ones") {
    Report a = base(kT0), b = base(kT0 + 30 * kDay);
    a.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"disk.temperature_c", Value{30.0}), prop(L"ata.crc_errors", Value{std::int64_t{1}})}));
    b.components.push_back(disk(L"storage/disk-1", L"Disk 0", {prop(L"disk.temperature_c", Value{31.0}), prop(L"ata.crc_errors", Value{std::int64_t{5}})}));
    b.findings = {finding(L"r.new", Status::Confirmed, L"Disk 0")};
    const Comparison c = compareReports(a, b);
    CHECK(c.changes.size() == 3);
    if (c.changes.size() == 3) {
        CHECK(c.changes[0].group == Group::NewProblems);
        CHECK(c.changes[1].group == Group::Errors);
        CHECK(c.changes[2].group == Group::Temperature);
    }
    CHECK(headline(c) == L"1 new problem, 1 value got worse.");
}

#include "core/compare/report_reader.h"
#include "core/export/report_export.h"
#include "sample_report.h"

TEST_CASE("diff: a report saved as JSON and read back compares equal to itself") {
    const Report original = pchc::test::makeSampleReport();
    auto loaded = readReportJson(exporting::toJson(original));
    CHECK(loaded.ok());
    if (!loaded) return;
    const Comparison c = compareReports(original, *loaded);
    CHECK(c.changes.empty());
    CHECK(c.warnings.empty() || !hasWarning(c, L"cannot be compared"));
    CHECK(c.intervalMs == std::nullopt);  // Same start time: no rate can be computed.
}
