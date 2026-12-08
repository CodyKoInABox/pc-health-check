#include <algorithm>

#include "core/config/config_report.h"
#include "core/config/display.h"
#include "core/config/labels.h"
#include "core/rules/facts.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::config;
namespace fact = pchc::rules::fact;

namespace {

const Component* byId(const std::vector<Component>& cs, std::wstring_view id) {
    for (const Component& c : cs)
        if (c.id == id) return &c;
    return nullptr;
}

const Property* prop(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

std::size_t countKey(const Component& c, std::wstring_view key) {
    return static_cast<std::size_t>(std::count_if(c.properties.begin(), c.properties.end(), [&](const Property& p) { return p.key == key; }));
}

ConfigInputs empty() {
    ConfigInputs in;
    in.displays = std::vector<DisplayReading>{};
    in.nvme = std::vector<NvmeLink>{};
    in.graphics.visualEffects = std::optional<std::int64_t>{};
    in.graphics.gameMode = std::optional<std::int64_t>{0};
    in.graphics.gpuScheduling = std::optional<std::int64_t>{2};
    return in;
}

}  // namespace

TEST_CASE("display: best refresh at the current resolution ignores interlaced and default modes") {
    const std::vector<DisplayMode> modes = {
        {2560, 1440, 60, false}, {2560, 1440, 144, false}, {2560, 1440, 165, true},
        {1920, 1080, 240, false}, {2560, 1440, 1, false}};
    CHECK(maxRefreshAt(modes, 2560, 1440) == 144u);
    CHECK(maxRefreshAt(modes, 1920, 1080) == 240u);
    CHECK(!(maxRefreshAt(modes, 3840, 2160).has_value()));
    CHECK(scalePercent(96) == 100);
    CHECK(scalePercent(120) == 125);
    CHECK(scalePercent(144) == 150);
}

TEST_CASE("config report: startup counts, items and unreadable sources") {
    ConfigInputs in = empty();
    in.startup.push_back({L"HKCU Run", StartupKind::RunKey,
                          std::vector<StartupEntry>{{L"OneDrive", L"OneDrive.exe", StartupKind::RunKey, true},
                                                    {L"Old", L"old.exe", StartupKind::RunKey, false}}});
    in.startup.push_back({L"Task Scheduler", StartupKind::LogonTask, Result<std::vector<StartupEntry>>::fail(L"denied")});
    const auto cs = buildConfigComponents(in);
    const Component* c = byId(cs, L"config/startup");
    CHECK(c);
    if (!(c)) return;
    CHECK(c->category == Category::Configuration);
    CHECK(std::get<std::int64_t>(prop(*c, fact::kCfgStartupEnabled)->value) == 1);
    CHECK(std::get<bool>(prop(*c, fact::kCfgStartupComplete)->value) == false);
    CHECK(countKey(*c, L"config.startup_item") == 2);
    CHECK(std::get<std::wstring>(prop(*c, L"config.startup_unreadable")->value) == L"Task Scheduler: denied");
    CHECK(prop(*c, L"config.startup_item")->source == L"HKCU Run");
}

TEST_CASE("config report: displays carry the current and best refresh rate, and scaling") {
    ConfigInputs in = empty();
    DisplayReading d;
    d.device = L"\\\\.\\DISPLAY1";
    d.monitor = L"DELL S2721DGF";
    d.primary = true;
    d.current = {2560, 1440, 60, false};
    d.modes = {{2560, 1440, 60, false}, {2560, 1440, 165, false}};
    d.dpi = 120;
    DisplayReading other = d;
    other.monitor.clear();
    other.current = {1280, 1024, 75, false};
    other.modes.clear();
    other.dpi.reset();
    in.displays = std::vector<DisplayReading>{d, other};
    const auto cs = buildConfigComponents(in);
    const Component* c = byId(cs, L"config/display/1");
    CHECK(c);
    if (!(c)) return;
    CHECK(c->name == L"Display 1: DELL S2721DGF");
    CHECK(std::get<std::int64_t>(prop(*c, fact::kDisplayRefreshHz)->value) == 60);
    CHECK(std::get<std::int64_t>(prop(*c, fact::kDisplayMaxRefreshHz)->value) == 165);
    CHECK(std::get<std::int64_t>(prop(*c, L"display.scale_pct")->value) == 125);
    const Component* c2 = byId(cs, L"config/display/2");
    CHECK(c2);
    if (!(c2)) return;
    CHECK(c2->name == L"Display 2");
    CHECK(std::holds_alternative<Unavailable>(prop(*c2, fact::kDisplayMaxRefreshHz)->value));
    CHECK(prop(*c2, L"display.scale_pct") == nullptr);
}

TEST_CASE("config report: a hardware-default refresh rate (0 or 1) is not a measurement") {
    ConfigInputs in = empty();
    DisplayReading d;
    d.current = {1920, 1200, 0, false};
    in.displays = std::vector<DisplayReading>{d};
    const auto cs = buildConfigComponents(in);
    CHECK(byId(cs, L"config/display/1") != nullptr);
    if (!byId(cs, L"config/display/1")) return;
    CHECK(std::holds_alternative<Unavailable>(prop(*byId(cs, L"config/display/1"), fact::kDisplayRefreshHz)->value));
}

TEST_CASE("config report: unreadable displays and NVMe links become unavailable facts") {
    ConfigInputs in = empty();
    in.displays = Result<std::vector<DisplayReading>>::fail(L"no desktop");
    in.nvme = Result<std::vector<NvmeLink>>::fail(L"SetupAPI failed");
    const auto cs = buildConfigComponents(in);
    CHECK(byId(cs, L"config/displays"));
    if (!(byId(cs, L"config/displays"))) return;
    CHECK(std::holds_alternative<Unavailable>(prop(*byId(cs, L"config/displays"), fact::kDisplayRefreshHz)->value));
    CHECK(byId(cs, L"config/nvme-links"));
    if (!(byId(cs, L"config/nvme-links"))) return;
    CHECK(std::holds_alternative<Unavailable>(prop(*byId(cs, L"config/nvme-links"), fact::kPcieLinkWidth)->value));
    CHECK(byId(cs, L"config/startup") == nullptr);  // No startup source was read at all.
}

TEST_CASE("config report: graphics settings decode, with not-set defaults") {
    const auto cs = buildConfigComponents(empty());
    const Component* g = byId(cs, L"config/graphics");
    CHECK(g);
    if (!(g)) return;
    CHECK(std::get<std::wstring>(prop(*g, fact::kCfgVisualEffects)->value) == L"Let Windows choose (not set)");
    CHECK(std::get<std::wstring>(prop(*g, fact::kCfgGameMode)->value) == L"Off");
    CHECK(std::get<std::wstring>(prop(*g, fact::kCfgGpuScheduling)->value) == L"On");
    CHECK(gameModeName(std::nullopt) == L"On (Windows default)");
    CHECK(gpuSchedulingName(std::optional<std::int64_t>{1}) == L"Off");
    CHECK(visualEffectsName(std::optional<std::int64_t>{2}) == L"Best performance");
    CHECK(visualEffectsName(std::optional<std::int64_t>{9}) == L"Unknown (9)");
}

TEST_CASE("config report: NVMe links name the drive and keep missing properties out") {
    ConfigInputs in = empty();
    NvmeLink l;
    l.controller = L"Standard NVM Express Controller";
    l.drive = L"Samsung SSD 980 1TB";
    l.width = Result<std::uint32_t>(2u);
    l.maxWidth = Result<std::uint32_t>(4u);
    l.speed = Result<std::uint32_t>::fail(L"Unexpected property type");
    in.nvme = std::vector<NvmeLink>{l};
    const auto cs = buildConfigComponents(in);
    const Component* c = byId(cs, L"config/nvme-link/1");
    CHECK(c);
    if (!(c)) return;
    CHECK(c->name == L"NVMe link: Samsung SSD 980 1TB");
    CHECK(std::get<std::int64_t>(prop(*c, fact::kPcieLinkWidth)->value) == 2);
    CHECK(std::holds_alternative<Unavailable>(prop(*c, fact::kPcieLinkGen)->value));
    CHECK(prop(*c, fact::kPcieMaxLinkGen) == nullptr);
}

TEST_CASE("config labels: known keys get text, unknown keys come back unchanged") {
    CHECK(propertyLabel(L"display.refresh_hz") == L"Refresh rate");
    CHECK(propertyLabel(L"something.else") == L"something.else");
}
