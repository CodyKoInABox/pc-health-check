#include <algorithm>

#include "core/cim.h"
#include "core/lifetime/lifetime_report.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::lifetime;

namespace {

constexpr std::int64_t kHour = 3'600'000;
constexpr std::int64_t kDay = 24 * kHour;

std::int64_t at(int y, int mo, int d, int h = 0) { return (daysFromCivil(y, mo, d) * 24 + h) * kHour; }

const Component* find(const LifetimeOutput& o, std::wstring_view id) {
    for (const Component& c : o.components)
        if (c.id == id) return &c;
    return nullptr;
}
const Property* prop(const Component* c, std::wstring_view key) {
    if (!c) return nullptr;
    for (const Property& p : c->properties)
        if (p.key == key) return &p;
    return nullptr;
}
const Finding* finding(const LifetimeOutput& o, std::wstring_view id) {
    for (const Finding& f : o.findings)
        if (f.ruleId == id) return &f;
    return nullptr;
}

// Numbers from the user's first real report (Windows 10 22H2, i9-9900K): uptime 4 d 6 h 35 min,
// last start 2026-12-04 15:24 UTC after an unexpected shutdown, Fast Startup on.
LifetimeInputs realLike() {
    LifetimeInputs in;
    in.nowUnixMs = at(2026, 12, 8, 22);
    in.uptimeMs = (4 * 24 + 6) * kHour + 35 * 60'000;
    in.awakeSinceStartMs = 80 * kHour;
    in.fastStartup = true;
    std::vector<PowerMarker> m;
    const std::int64_t window = at(2026, 9, 10);
    const std::int64_t boot = in.nowUnixMs - *in.uptimeMs;
    m.push_back({window + kHour, MarkerKind::Start, StartHint::ColdBoot});
    m.push_back({window + 9 * kHour, MarkerKind::Stop});
    m.push_back({boot, MarkerKind::Start, StartHint::ColdBoot});
    m.push_back({boot + 1000, MarkerKind::Crash});
    m.push_back({boot + 2 * kDay, MarkerKind::Stop});                          // hybrid shutdown (Kernel-Power 42)
    m.push_back({boot + 2 * kDay + 10 * kHour, MarkerKind::Start, StartHint::FastStartup});
    in.history = buildPowerHistory(std::move(m), window, in.nowUnixMs, false);
    in.gpus = std::vector<DeviceDates>{
        {L"NVIDIA GeForce RTX 4060 Ti", at(2024, 3, 2), at(2026, 12, 4), L"PCI"},
        {L"Microsoft Basic Display Adapter", at(2023, 7, 14), at(2023, 7, 14), L"ROOT"},
    };
    in.monitors = std::vector<MonitorReading>{{L"Generic PnP Monitor", Result<std::vector<std::uint8_t>>::fail(L"The monitor reported no EDID to Windows"), at(2023, 7, 14)}};
    return in;
}

}  // namespace

TEST_CASE("lifetime: uptime component separates the kernel start from the last power-on") {
    const auto out = buildLifetime(realLike());
    const Component* up = find(out, kUptimeId);
    CHECK(up != nullptr);
    CHECK(prop(up, L"lifetime.uptime_h") && std::get<double>(prop(up, L"lifetime.uptime_h")->value) == 102.6);
    CHECK(prop(up, L"lifetime.kernel_started") && std::get<std::wstring>(prop(up, L"lifetime.kernel_started")->value) == L"2026-12-04 15:25:00 UTC");
    CHECK(prop(up, L"lifetime.awake_since_start_h") && std::get<double>(prop(up, L"lifetime.awake_since_start_h")->value) == 80.0);
    CHECK(prop(up, L"lifetime.fast_startup") && std::get<bool>(prop(up, L"lifetime.fast_startup")->value));
    const Property* kind = prop(up, L"lifetime.last_power_on_kind");
    CHECK(kind && std::get<std::wstring>(kind->value).starts_with(L"Fast Startup"));
    // Fast Startup on and the last power-on is days after the kernel start: say so.
    const Finding* f = finding(out, L"lifetime.fast-startup-uptime");
    CHECK(f && f->status == Status::Info);
    CHECK(f && f->title.find(L"last switched on") != std::wstring::npos);
}

TEST_CASE("lifetime: history numbers are a labeled minimum over the log window") {
    const auto out = buildLifetime(realLike());
    const Component* h = find(out, kHistoryId);
    CHECK(h != nullptr);
    CHECK(std::get<std::wstring>(prop(h, L"lifetime.log_since")->value) == L"2026-09-10 00:00:00 UTC");
    CHECK(std::get<std::int64_t>(prop(h, L"lifetime.boots")->value) == 3);
    CHECK(std::get<std::int64_t>(prop(h, L"lifetime.fast_boots")->value) == 1);
    CHECK(std::get<std::int64_t>(prop(h, L"lifetime.unknown_end_sessions")->value) == 0);
    CHECK(std::get<std::int64_t>(prop(h, L"lifetime.unexpected_shutdowns")->value) == 1);
    // 8 h + 48 h + the ongoing fast-startup session.
    const double awake = std::get<double>(prop(h, L"lifetime.awake_h")->value);
    CHECK(awake > 56.0 && awake < 120.0);
    CHECK(prop(h, L"lifetime.awake_h")->unit == L"h");
    CHECK(!prop(h, L"lifetime.log_capped"));
    const Finding* f = finding(out, L"lifetime.history");
    CHECK(f && f->status == Status::Info && f->title.starts_with(L"Awake at least "));
    CHECK(f && f->explanation.find(L"only goes back to 2026-09-10") != std::wstring::npos);
}

TEST_CASE("lifetime: sessions with no recorded end are not called crashes when Windows logged few") {
    // Real report: 391 sessions with no recorded end, 18 unexpected shutdowns logged.
    LifetimeInputs in = realLike();
    std::vector<PowerMarker> m;
    const std::int64_t window = at(2026, 9, 10);
    for (int i = 0; i < 5; ++i) m.push_back({window + (i * 4 + 1) * kHour, MarkerKind::Start, StartHint::None});
    m.push_back({window + 2 * kDay, MarkerKind::Crash});
    in.history = buildPowerHistory(std::move(m), window, in.nowUnixMs, false);
    const auto out = buildLifetime(in);
    const Component* h = find(out, kHistoryId);
    CHECK(std::get<std::int64_t>(prop(h, L"lifetime.unknown_end_sessions")->value) == 4);
    CHECK(std::get<std::int64_t>(prop(h, L"lifetime.unexpected_shutdowns")->value) == 1);
    CHECK(prop(h, L"lifetime.unknown_end_short") != nullptr);
    CHECK(prop(h, L"lifetime.unknown_end_median_h") != nullptr && prop(h, L"lifetime.unknown_end_span_h") != nullptr);
    CHECK(prop(h, L"lifetime.stops_while_off") != nullptr);
    CHECK(prop(h, L"lifetime.event_counts") == nullptr);  // Only when the collector tallied events.
    const Finding* f = finding(out, L"lifetime.history");
    CHECK(f && f->explanation.find(L"4 session(s) have no recorded end") != std::wstring::npos);
    CHECK(f && f->explanation.find(L"Only 1 unexpected shutdown(s)") != std::wstring::npos);
    CHECK(f && f->explanation.find(L"ended without a recorded shutdown (crash") == std::wstring::npos);

    // Few enough to be the logged crash: the plain wording stays.
    std::vector<PowerMarker> one;
    one.push_back({window + kHour, MarkerKind::Start, StartHint::ColdBoot});
    one.push_back({window + 2 * kDay, MarkerKind::Start, StartHint::ColdBoot});
    one.push_back({window + 2 * kDay + 1000, MarkerKind::Crash});
    in.history = buildPowerHistory(std::move(one), window, in.nowUnixMs, false);
    const auto outOne = buildLifetime(in);
    const Finding* g = finding(outOne, L"lifetime.history");
    CHECK(g && g->explanation.find(L"1 session(s) ended without a recorded shutdown (crash, reset or power loss)") != std::wstring::npos);
}

TEST_CASE("lifetime: GPU on-time is an estimate clipped to the log, software adapters skipped") {
    const auto out = buildLifetime(realLike());
    std::size_t gpus = 0;
    for (const Component& c : out.components)
        if (c.id.starts_with(kGpuIdPrefix)) ++gpus;
    CHECK(gpus == 1);
    const Component* g = find(out, L"lifetime/gpu/0");
    CHECK(g && g->name == L"NVIDIA GeForce RTX 4060 Ti" && g->category == Category::Graphics);
    const Property* est = prop(g, L"lifetime.gpu_on_hours_estimate");
    CHECK(est && est->source.starts_with(L"Estimate:"));
    CHECK(std::get<std::wstring>(prop(g, L"lifetime.estimate_from")->value) == L"2026-09-10");  // installed earlier
    CHECK(std::get<std::wstring>(prop(g, L"lifetime.estimate_note")->value).find(L"real total is higher") != std::wstring::npos);
    CHECK(std::get<std::wstring>(prop(g, L"lifetime.device_first_installed")->value) == L"2024-03-02");

    // Installed after the log begins: the estimate covers its whole life in Windows.
    auto in = realLike();
    (*in.gpus)[0].firstInstallUnixMs = at(2026, 12, 6);
    const auto late = buildLifetime(in);
    const Component* lg = find(late, L"lifetime/gpu/0");
    CHECK(std::get<std::wstring>(prop(lg, L"lifetime.estimate_from")->value) == L"2026-12-06");
    CHECK(std::get<std::wstring>(prop(lg, L"lifetime.estimate_note")->value).starts_with(L"Covers the whole time"));
}

TEST_CASE("lifetime: a virtual display on the ROOT bus is not a graphics card") {
    // From a real report: a VR headset's driver adds "Meta Virtual Monitor" (ROOT\\DISPLAY) next to the RTX card (PCI).
    auto in = realLike();
    in.gpus = std::vector<DeviceDates>{
        {L"Meta Virtual Monitor", at(2025, 6, 8), at(2026, 12, 4), L"ROOT"},
        {L"NVIDIA GeForce RTX 4060 Ti", at(2023, 7, 14), at(2026, 12, 4), L"PCI"},
    };
    const auto out = buildLifetime(in);
    std::size_t gpus = 0;
    for (const Component& c : out.components)
        if (c.id.starts_with(kGpuIdPrefix)) ++gpus;
    CHECK(gpus == 1);
    CHECK(find(out, L"lifetime/gpu/0") && find(out, L"lifetime/gpu/0")->name == L"NVIDIA GeForce RTX 4060 Ti");

    // With no PCI adapter at all (a virtual machine, an unknown bus) nothing is hidden by the bus.
    in.gpus = std::vector<DeviceDates>{{L"Some Display Driver", at(2025, 6, 8), at(2026, 12, 4), L"ROOT"}};
    CHECK(find(buildLifetime(in), L"lifetime/gpu/0"));
    in.gpus = std::vector<DeviceDates>{{L"Old Card", at(2025, 6, 8), at(2026, 12, 4), L""}};
    CHECK(find(buildLifetime(in), L"lifetime/gpu/0"));
}

TEST_CASE("lifetime: unreadable sources become unavailable with the reason, never zero") {
    LifetimeInputs in;
    in.nowUnixMs = at(2026, 12, 8);
    in.uptimeMs = 5 * kHour;
    in.awakeSinceStartMs = Result<std::int64_t>::fail(L"not supported");
    in.fastStartup = Result<bool>::fail(L"HiberbootEnabled: not found");
    in.history = Result<PowerHistory>::fail(L"The System event log could not be read: Access is denied");
    in.gpus = std::vector<DeviceDates>{{L"Contoso GPU", Result<std::int64_t>::fail(L"not recorded"), Result<std::int64_t>::fail(L"not recorded"), L"PCI"}};
    in.monitors = Result<std::vector<MonitorReading>>::fail(L"no monitors");
    const auto out = buildLifetime(in);
    const Component* h = find(out, kHistoryId);
    CHECK(h && !isAvailable(prop(h, L"lifetime.awake_h")->value));
    const Finding* f = finding(out, L"lifetime.history");
    CHECK(f && f->status == Status::Unavailable);
    CHECK(!finding(out, L"lifetime.fast-startup-uptime"));
    const Property* est = prop(find(out, L"lifetime/gpu/0"), L"lifetime.gpu_on_hours_estimate");
    CHECK(est && !isAvailable(est->value));
    CHECK(std::get<Unavailable>(est->value).reason.find(L"Access is denied") != std::wstring::npos);
    CHECK(!isAvailable(prop(find(out, kUptimeId), L"lifetime.fast_startup")->value));
    for (const Component& c : out.components) CHECK(!c.id.starts_with(kMonitorIdPrefix));

    // History readable but the card's install date is not: no share of the history is claimed.
    in.history = buildPowerHistory({}, in.nowUnixMs - kDay, in.nowUnixMs, false);
    const auto out2 = buildLifetime(in);
    const Property* est2 = prop(find(out2, L"lifetime/gpu/0"), L"lifetime.gpu_on_hours_estimate");
    CHECK(est2 && !isAvailable(est2->value));
    const Finding* f2 = finding(out2, L"lifetime.history");
    CHECK(f2 && f2->status == Status::Unavailable);  // A log with no markers is not "0 hours".
}

TEST_CASE("lifetime: monitor EDID failures keep the device and say why") {
    const auto out = buildLifetime(realLike());
    const Component* m = find(out, L"lifetime/monitor/0");
    CHECK(m && m->name == L"Generic PnP Monitor");
    const Property* made = prop(m, L"lifetime.monitor_made");
    CHECK(made && !isAvailable(made->value));
    CHECK(std::get<std::wstring>(prop(m, L"lifetime.device_first_installed")->value) == L"2023-07-14");
}

TEST_CASE("lifetime: devices Windows gives no name are named by position") {
    LifetimeInputs in = realLike();
    in.gpus = std::vector<DeviceDates>{{L"", at(2024, 1, 2), at(2026, 12, 1), L"PCI"}};
    in.monitors = std::vector<MonitorReading>{
        {L"", Result<std::vector<std::uint8_t>>::fail(L"The monitor reported no EDID to Windows"), at(2023, 7, 14)}};
    const auto out = buildLifetime(in);
    CHECK(find(out, L"lifetime/gpu/0") && find(out, L"lifetime/gpu/0")->name == L"Graphics adapter 1");
    CHECK(find(out, L"lifetime/monitor/0") && find(out, L"lifetime/monitor/0")->name == L"Monitor 1");
}

TEST_CASE("lifetime: helpers") {
    CHECK(hoursOf(0) == 0.0);
    CHECK(hoursOf(90 * 60'000) == 1.5);
    CHECK(hoursOf(15711LL * kHour) == 15711.0);
    CHECK(isSoftwareDisplayDevice(L"Microsoft Basic Display Adapter"));
    CHECK(isSoftwareDisplayDevice(L"microsoft remote display adapter"));
    CHECK(!isSoftwareDisplayDevice(L"NVIDIA GeForce RTX 4060 Ti"));
    CHECK(propertyLabel(L"lifetime.awake_h") == L"Awake time (at least)");
    CHECK(propertyLabel(L"lifetime.unknown") == L"lifetime.unknown");
    CHECK(isLifetimeComponent(L"lifetime/gpu/0"));
    CHECK(!isLifetimeComponent(L"gpu/0"));
}

TEST_CASE("lifetime: the GPU on-time label says it is a minimum, like the Overview row") {
    CHECK(propertyLabel(L"lifetime.gpu_on_hours_estimate") == L"On-time (estimate, at least)");
    CHECK(propertyLabel(L"lifetime.awake_h") == L"Awake time (at least)");
}
