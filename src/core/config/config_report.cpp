#include "core/config/config_report.h"

#include "core/rules/facts.h"

namespace pchc::config {
namespace {

namespace fact = rules::fact;

constexpr const wchar_t* kSrcStartup = L"Run keys, Startup folders, Task Scheduler";
constexpr const wchar_t* kSrcDisplay = L"Display settings (EnumDisplaySettingsEx)";
constexpr const wchar_t* kSrcDpi = L"Monitor DPI (GetDpiForMonitor)";
constexpr const wchar_t* kSrcRegistry = L"Registry";
constexpr const wchar_t* kSrcSetupApi = L"SetupAPI (PCI device properties)";

struct Builder {
    Component c;
    Builder(std::wstring id, std::wstring name) : c{std::move(id), Category::Configuration, std::move(name), {}} {}
    void add(const wchar_t* key, Value v, const wchar_t* source, const wchar_t* unit = L"") {
        c.properties.push_back({key, std::move(v), unit, source});
    }
    void count(const wchar_t* key, unsigned n, const wchar_t* source) { add(key, Value{std::int64_t{n}}, source); }
    void na(const wchar_t* key, const std::wstring& reason, const wchar_t* source, const wchar_t* unit = L"") {
        add(key, Value{Unavailable{reason}}, source, unit);
    }
    void link(const wchar_t* key, const std::optional<Result<std::uint32_t>>& v, const wchar_t* unit) {
        if (!v) return;
        if (*v) add(key, Value{std::int64_t{**v}}, kSrcSetupApi, unit);
        else na(key, v->error(), kSrcSetupApi, unit);
    }
};

Component startupComponent(const std::vector<StartupSource>& sources) {
    Builder b(L"config/startup", L"Startup programs");
    const StartupCounts n = countStartup(sources);
    b.count(fact::kCfgStartupEnabled, n.enabled, kSrcStartup);
    b.count(L"config.startup_disabled", n.disabled, kSrcStartup);
    b.count(L"config.startup_run_keys", n.runKeys, L"Registry Run / RunOnce keys");
    b.count(L"config.startup_folder_items", n.folders, L"Startup folders");
    b.count(L"config.startup_logon_tasks", n.tasks, L"Task Scheduler (logon trigger)");
    b.add(fact::kCfgStartupComplete, Value{n.complete()}, kSrcStartup);
    for (const std::wstring& u : n.unreadable) b.add(L"config.startup_unreadable", Value{u}, kSrcStartup);
    for (const StartupSource& s : sources)
        if (s.entries)
            for (const StartupEntry& e : *s.entries) b.add(L"config.startup_item", Value{describeEntry(e)}, s.label.c_str());
    return std::move(b.c);
}

void addDisplays(const Result<std::vector<DisplayReading>>& displays, std::vector<Component>& out) {
    if (!displays) {
        Builder b(L"config/displays", L"Displays");
        b.na(fact::kDisplayRefreshHz, displays.error(), kSrcDisplay, L"Hz");
        out.push_back(std::move(b.c));
        return;
    }
    for (std::size_t i = 0; i < displays->size(); ++i) {
        const DisplayReading& d = (*displays)[i];
        const std::wstring n = std::to_wstring(i + 1);
        Builder b(L"config/display/" + n, L"Display " + n + (d.monitor.empty() ? L"" : L": " + d.monitor));
        b.add(L"display.device", Value{d.device}, kSrcDisplay);
        if (!d.adapter.empty()) b.add(L"display.adapter", Value{d.adapter}, kSrcDisplay);
        b.add(L"display.primary", Value{d.primary}, kSrcDisplay);
        const DisplayMode& m = d.current;
        b.add(L"display.resolution", Value{std::to_wstring(m.width) + L" \u00D7 " + std::to_wstring(m.height)}, kSrcDisplay);
        if (m.hz > 1) b.add(fact::kDisplayRefreshHz, Value{std::int64_t{m.hz}}, kSrcDisplay, L"Hz");
        else b.na(fact::kDisplayRefreshHz, L"the driver reports only \"hardware default\", not a rate", kSrcDisplay, L"Hz");
        if (const auto best = maxRefreshAt(d.modes, m.width, m.height))
            b.add(fact::kDisplayMaxRefreshHz, Value{std::int64_t{*best}}, kSrcDisplay, L"Hz");
        else
            b.na(fact::kDisplayMaxRefreshHz, L"Windows listed no other mode at this resolution", kSrcDisplay, L"Hz");
        std::uint32_t any = 0;
        for (const DisplayMode& x : d.modes)
            if (!x.interlaced && x.hz > any) any = x.hz;
        if (any) b.add(L"display.highest_refresh_any_hz", Value{std::int64_t{any}}, kSrcDisplay, L"Hz");
        if (d.dpi) b.add(L"display.scale_pct", Value{std::int64_t{scalePercent(*d.dpi)}}, kSrcDpi, L"%");
        out.push_back(std::move(b.c));
    }
}

Component graphicsComponent(const GraphicsSettings& g) {
    Builder b(L"config/graphics", L"Graphics and visual settings");
    const auto add = [&](const wchar_t* key, const OptionalSetting& v, std::wstring (*name)(const std::optional<std::int64_t>&)) {
        if (v) b.add(key, Value{name(*v)}, kSrcRegistry);
        else b.na(key, v.error(), kSrcRegistry);
    };
    add(fact::kCfgVisualEffects, g.visualEffects, visualEffectsName);
    add(fact::kCfgGameMode, g.gameMode, gameModeName);
    add(fact::kCfgGpuScheduling, g.gpuScheduling, gpuSchedulingName);
    return std::move(b.c);
}

void addNvme(const Result<std::vector<NvmeLink>>& links, std::vector<Component>& out) {
    if (!links) {
        Builder b(L"config/nvme-links", L"NVMe links");
        b.na(fact::kPcieLinkWidth, links.error(), kSrcSetupApi, L"lanes");
        out.push_back(std::move(b.c));
        return;
    }
    for (std::size_t i = 0; i < links->size(); ++i) {
        const NvmeLink& l = (*links)[i];
        Builder b(L"config/nvme-link/" + std::to_wstring(i + 1), L"NVMe link: " + (l.drive.empty() ? l.controller : l.drive));
        b.add(L"pcie.controller", Value{l.controller}, kSrcSetupApi);
        b.link(fact::kPcieLinkWidth, l.width, L"lanes");
        b.link(fact::kPcieMaxLinkWidth, l.maxWidth, L"lanes");
        b.link(fact::kPcieLinkGen, l.speed, L"");
        b.link(fact::kPcieMaxLinkGen, l.maxSpeed, L"");
        out.push_back(std::move(b.c));
    }
}

}  // namespace

std::wstring visualEffectsName(const std::optional<std::int64_t>& v) {
    if (!v) return L"Let Windows choose (not set)";
    switch (*v) {
        case 0: return L"Let Windows choose";
        case 1: return L"Best appearance";
        case 2: return L"Best performance";
        case 3: return L"Custom";
    }
    return L"Unknown (" + std::to_wstring(*v) + L")";
}

std::wstring gameModeName(const std::optional<std::int64_t>& v) {
    if (!v) return L"On (Windows default)";
    return *v == 0 ? L"Off" : L"On";
}

std::wstring gpuSchedulingName(const std::optional<std::int64_t>& v) {
    if (!v) return L"Not set (Windows decides)";
    if (*v == 2) return L"On";
    if (*v == 1) return L"Off";
    return L"Unknown (" + std::to_wstring(*v) + L")";
}

std::vector<Component> buildConfigComponents(const ConfigInputs& in) {
    std::vector<Component> out;
    if (!in.startup.empty()) out.push_back(startupComponent(in.startup));
    addDisplays(in.displays, out);
    out.push_back(graphicsComponent(in.graphics));
    addNvme(in.nvme, out);
    return out;
}

}  // namespace pchc::config
