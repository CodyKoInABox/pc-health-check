#include "collectors/power_collector.h"

#include "core/power/battery_info.h"
#include "platform/power.h"

namespace pchc {

const CollectorInfo& PowerCollector::info() const noexcept {
    // Everything is readable by a standard user. The id starts with "battery." so a run that did not
    // finish is filed under Battery by the coverage rule.
    static const CollectorInfo kInfo{L"battery.power", L"Battery and power", Category::Battery, Access::User,
                                     Intensity::Passive, 1};
    return kInfo;
}

void PowerCollector::collect(const CollectContext& ctx, CollectorOutput& out) {
    ctx.step(L"Looking for batteries", 0.0);
    auto batteries = platform::readBatteries();
    if (!batteries) {
        out.components.push_back(power::noBatteryComponent(batteries.error()));
        out.outcome = RunOutcome::Partial;
        out.message = batteries.error();
    } else if (batteries->empty()) {
        out.components.push_back(power::noBatteryComponent(L""));
    } else {
        for (const power::BatteryReading& r : *batteries) {
            out.components.push_back(power::batteryComponent(r));
            if (!r.information && !r.status) {
                out.outcome = RunOutcome::Partial;
                out.message = L"A battery could not be read: " + r.information.error();
            }
        }
    }
    if (ctx.cancelled()) return;

    ctx.step(L"Reading power settings", 0.6);
    out.components.push_back(power::powerSettingsComponent(platform::readPowerSettings()));
    ctx.step(L"Done", 1.0);
}

}  // namespace pchc
