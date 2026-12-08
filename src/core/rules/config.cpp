#include "core/rules/config.h"

#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

constexpr Category Cfg = Category::Configuration;

constexpr RuleInfo kRules[] = {
    {L"config.startup-programs", Cfg, L"Programs that start with Windows", L"config.startup_enabled, config.startup_complete",
     L">= 25 enabled = possible (bottleneck); fewer = information", L"Heuristic; Run / RunOnce keys, Startup folders, "
     L"Task Scheduler logon tasks outside \\Microsoft\\, Task Manager's StartupApproved switches"},
    {L"config.display-refresh", Cfg, L"Display refresh rate", L"display.refresh_hz, display.max_refresh_hz",
     L"At least 2 Hz below the best mode at the same resolution = possible", L"EnumDisplaySettingsEx current mode and mode list"},
    {L"config.graphics-settings", Cfg, L"Game Mode, GPU scheduling and visual effects",
     L"config.game_mode, config.gpu_scheduling, config.visual_effects", L"Shown for information only",
     L"Registry (AutoGameModeEnabled, HwSchMode, VisualFXSetting)"},
    {L"config.nvme-link", Cfg, L"NVMe PCI Express link", L"pcie.link_width, pcie.max_link_width, pcie.link_gen, pcie.max_link_gen",
     L"Fewer lanes than the drive supports = possible; lower generation = information",
     L"Windows PCI driver link properties (DEVPKEY_PciDevice_*)"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

void startupPrograms(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"config.startup-programs");
    const auto n = f.number(fact::kCfgStartupEnabled);
    if (noteUnavailable(n, r, c, L"the programs that start with Windows", out) || !n.present()) return;
    const auto complete = f.flag(fact::kCfgStartupComplete);
    const bool partial = complete.present() && !complete.value;
    const std::wstring count = (partial ? L"At least " : L"") + num(n.value);
    FindingParts p;
    p.evidence = evidenceFrom({n.property, complete.property});
    if (n.value >= threshold::kStartupProgramsPossible) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Bottleneck};
        p.title = count + L" programs start with Windows";
        p.explanation = L"Each one loads at sign-in and many keep running in the background, so this many can make "
                        L"start-up slow and use memory. Which ones you need is your call.";
        p.recommendation = L"Review them in Task Manager > Startup apps and turn off the ones you do not need.";
    } else {
        p.status = Status::Info;
        p.title = count + L" program(s) start with Windows";
        p.explanation = L"Shown for information. The list is on the Configuration tab and in Task Manager > Startup apps.";
    }
    if (partial) p.explanation += L" Some places could not be read, so the real number may be higher.";
    out.push_back(makeFinding(r, c, std::move(p)));
}

void displayRefresh(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"config.display-refresh");
    const auto hz = f.number(fact::kDisplayRefreshHz);
    if (noteUnavailable(hz, r, c, L"the display mode", out) || !hz.present()) return;
    const auto best = f.number(fact::kDisplayMaxRefreshHz);
    if (!best.present()) return;  // Unknown best mode: shown on the tab, nothing to judge.
    FindingParts p;
    p.evidence = evidenceFrom({hz.property, best.property});
    if (best.value - hz.value >= threshold::kRefreshGapHzPossible) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Bottleneck, Tag::Misconfiguration};
        p.title = L"The display runs at " + num(hz.value) + L" Hz but supports " + num(best.value) + L" Hz";
        p.explanation = L"Windows often keeps a new monitor at 60 Hz. A higher refresh rate makes motion smoother. "
                        L"The cable or port can also limit it.";
        p.recommendation = L"Choose the higher rate in Settings > System > Display > Advanced display > Refresh rate. "
                           L"If it is missing, try a DisplayPort or newer HDMI cable.";
    } else {
        p.status = Status::Ok;
        p.title = L"The display uses its highest refresh rate at this resolution (" + num(hz.value) + L" Hz)";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void graphicsSettings(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"config.graphics-settings");
    const auto game = f.text(fact::kCfgGameMode);
    const auto hags = f.text(fact::kCfgGpuScheduling);
    const auto fx = f.text(fact::kCfgVisualEffects);
    if (!game.present() && !hags.present() && !fx.present()) return;  // Unreadable ones show on the tab.
    std::wstring title;
    const auto part = [&](const wchar_t* name, const Fact<std::wstring>& v) {
        if (!v.present()) return;
        if (!title.empty()) title += L" \u00B7 ";
        title += std::wstring(name) + L": " + v.value;
    };
    part(L"Game Mode", game);
    part(L"GPU scheduling", hags);
    part(L"Visual effects", fx);
    FindingParts p;
    p.status = Status::Info;
    p.evidence = evidenceFrom({game.property, hags.property, fx.property});
    p.title = title;
    p.explanation = L"Shown for information. Game Mode and hardware-accelerated GPU scheduling help some games and "
                    L"not others; \"Best performance\" visual effects only matter on very slow graphics.";
    out.push_back(makeFinding(r, c, std::move(p)));
}

void nvmeLink(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"config.nvme-link");
    const auto width = f.number(fact::kPcieLinkWidth);
    if (noteUnavailable(width, r, c, L"the NVMe PCI Express links", out) || !width.present()) return;
    const auto maxWidth = f.number(fact::kPcieMaxLinkWidth);
    const auto gen = f.number(fact::kPcieLinkGen);
    const auto maxGen = f.number(fact::kPcieMaxLinkGen);
    if (!maxWidth.present() || maxWidth.value <= 0) return;
    FindingParts p;
    p.evidence = evidenceFrom({width.property, maxWidth.property, gen.property, maxGen.property});
    if (width.value < maxWidth.value) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Bottleneck};
        p.title = L"The NVMe drive uses x" + num(width.value) + L" of its x" + num(maxWidth.value) + L" PCIe lanes";
        p.explanation = L"Fewer lanes limit the drive's top speed. The M.2 slot may share lanes with another slot or "
                        L"only wire some of them; the board manual says which.";
        p.recommendation = L"Check the motherboard manual for the M.2 slot's lanes, or move the drive to a full x4 slot.";
    } else if (gen.present() && maxGen.present() && gen.value < maxGen.value) {
        p.status = Status::Info;
        p.title = L"The NVMe link runs at PCIe generation " + num(gen.value) + L" of " + num(maxGen.value);
        p.explanation = L"The slot may be an older generation than the drive, or power saving may lower the speed "
                        L"while the drive is idle. Sequential speed tops out lower; everyday use barely changes.";
    } else {
        p.status = Status::Ok;
        p.title = L"The NVMe link uses all x" + num(width.value) + L" lanes";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

}  // namespace

std::span<const RuleInfo> configRules() { return kRules; }

void evaluateConfig(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        if (c.category != Cfg) continue;
        const Facts f(c);
        startupPrograms(c, f, out);
        displayRefresh(c, f, out);
        graphicsSettings(c, f, out);
        nvmeLink(c, f, out);
    }
}

}  // namespace pchc::rules
