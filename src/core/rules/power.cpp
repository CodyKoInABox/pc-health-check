#include "core/rules/power.h"

#include <cmath>

#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

constexpr RuleInfo kRules[] = {
    {L"battery.present", Category::Battery, L"Battery presence", L"battery.present",
     L"No battery = information (a desktop, or the battery is removed)", L"SetupAPI battery device interface"},
    {L"battery.cycle-count", Category::Battery, L"Battery charge cycles", L"battery.cycle_count",
     L">= 500 cycles info, >= 1000 possible (heuristic; vendors rate 300 to 1000 cycles)",
     L"Cycle count reported by the battery; Heuristic"},
    {L"power.cpu-max-state", Category::Configuration, L"Processor speed cap on mains power", L"power.cpu_max_state_ac_pct",
     L"Maximum processor state below 100 % on mains power = possible", L"Active power plan setting (PowerReadACValueIndex)"},
    {L"power.fast-startup", Category::Configuration, L"Fast Startup", L"power.fast_startup",
     L"On = information (shutdown is a partial hibernate)", L"HKLM Session Manager\\Power HiberbootEnabled"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

void presence(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto present = f.flag(fact::kBatteryPresent);
    if (noteUnavailable(present, rule(L"battery.present"), c, L"Battery presence", out)) return;
    if (!present.present() || present.value) return;
    FindingParts p;
    p.status = Status::Info;
    p.evidence = evidenceFrom({present.property});
    p.title = L"No battery (desktop)";
    p.explanation = L"Windows lists no battery, so this is a desktop computer or the battery is removed. Battery checks do "
                    L"not apply.";
    out.push_back(makeFinding(rule(L"battery.present"), c, std::move(p)));
}

void cycles(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto count = f.number(fact::kBatteryCycleCount);
    // Many batteries do not report a count; that is not worth a finding of its own.
    if (!count.present()) return;
    FindingParts p;
    p.tags = TagSet{Tag::Wear};
    p.evidence = evidenceFrom({count.property});
    const std::wstring n = num(count.value);
    if (count.value >= threshold::kBatteryCyclesPossible) {
        p.status = Status::Possible;
        p.title = L"The battery has been through " + n + L" charge cycles";
        p.explanation = L"Laptop batteries are usually rated for roughly 300 to 1000 full charge cycles before they hold "
                        L"about 80 % of their original capacity. This is a rule of thumb, not a measurement of this "
                        L"battery's health; check the wear figure.";
        p.recommendation = L"If runtime is short, consider replacing the battery.";
    } else if (count.value >= threshold::kBatteryCyclesInfo) {
        p.status = Status::Info;
        p.title = L"The battery has been through " + n + L" charge cycles";
        p.explanation = L"Batteries lose capacity with use; many are rated for 300 to 1000 full cycles.";
    } else {
        p.status = Status::Ok;
        p.title = L"The battery has few charge cycles (" + n + L")";
        p.explanation = L"The cycle count is well within what batteries are usually rated for.";
    }
    out.push_back(makeFinding(rule(L"battery.cycle-count"), c, std::move(p)));
}

void cpuCap(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto max = f.number(fact::kPowerCpuMaxAcPct);
    if (noteUnavailable(max, rule(L"power.cpu-max-state"), c, L"Processor maximum state", out)) return;
    if (!max.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({max.property});
    if (max.value < 100.0) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Bottleneck, Tag::Misconfiguration};
        p.title = L"The processor is limited to " + num(max.value) + L" % of its speed on mains power";
        p.explanation = L"The active power plan caps the maximum processor state, which keeps the computer slower than it "
                        L"could be. This is sometimes set on purpose to run cooler or quieter.";
        p.recommendation = L"If you did not choose this, set Maximum processor state to 100 % under Power Options > "
                           L"Change plan settings > Advanced.";
    } else {
        p.status = Status::Ok;
        p.title = L"The processor may use its full speed on mains power";
        p.explanation = L"The active power plan does not cap the maximum processor state.";
    }
    out.push_back(makeFinding(rule(L"power.cpu-max-state"), c, std::move(p)));
}

void fastStartup(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto on = f.flag(fact::kPowerFastStartup);
    if (!on.present() || !on.value) return;
    FindingParts p;
    p.status = Status::Info;
    p.evidence = evidenceFrom({on.property});
    p.title = L"Fast Startup is on";
    p.explanation = L"With Fast Startup, Shut down saves the system state like hibernation instead of fully stopping Windows. "
                    L"That boots faster, but updates, driver changes and some problems only clear after Restart.";
    p.recommendation = L"Use Restart (not Shut down) when troubleshooting or after updates.";
    out.push_back(makeFinding(rule(L"power.fast-startup"), c, std::move(p)));
}

}  // namespace

std::span<const RuleInfo> powerRules() { return kRules; }

void evaluatePower(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        const Facts f(c);
        if (c.category == Category::Battery) {
            presence(c, f, out);
            cycles(c, f, out);
        } else if (c.id == L"power/settings") {
            cpuCap(c, f, out);
            fastStartup(c, f, out);
        }
    }
}

}  // namespace pchc::rules
