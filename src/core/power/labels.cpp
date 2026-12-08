#include "core/power/labels.h"

namespace pchc::power {
namespace {

struct Label {
    std::wstring_view key, text;
};

constexpr Label kLabels[] = {
    {L"battery.present", L"Battery present"},
    {L"battery.manufacturer", L"Maker"},
    {L"battery.serial", L"Serial number (masked)"},
    {L"battery.manufacture_date", L"Manufacture date"},
    {L"battery.chemistry", L"Chemistry"},
    {L"battery.rechargeable", L"Rechargeable"},
    {L"battery.design_capacity_mwh", L"Design capacity"},
    {L"battery.full_charge_capacity_mwh", L"Full-charge capacity"},
    {L"battery.wear_pct", L"Wear"},
    {L"battery.cycle_count", L"Charge cycles"},
    {L"battery.power_source", L"Power source"},
    {L"battery.state", L"State"},
    {L"battery.charge_pct", L"Charge level"},
    {L"battery.remaining_mwh", L"Remaining charge"},
    {L"battery.rate_mw", L"Charge (+) / discharge (-) rate"},
    {L"battery.voltage_mv", L"Voltage"},
    {L"power.plan_name", L"Active power plan"},
    {L"power.plan_guid", L"Power plan GUID"},
    {L"power.on_ac", L"Running on mains power"},
    {L"power.cpu_min_state_ac_pct", L"Processor minimum state, mains"},
    {L"power.cpu_max_state_ac_pct", L"Processor maximum state, mains"},
    {L"power.cpu_min_state_dc_pct", L"Processor minimum state, battery"},
    {L"power.cpu_max_state_dc_pct", L"Processor maximum state, battery"},
    {L"power.fast_startup", L"Fast Startup"},
    {L"power.hibernate_enabled", L"Hibernation available"},
    {L"power.sleep_s1", L"Sleep state S1 supported"},
    {L"power.sleep_s2", L"Sleep state S2 supported"},
    {L"power.sleep_s3", L"Sleep (S3) supported"},
    {L"power.sleep_s4", L"Hibernate (S4) supported"},
    {L"power.modern_standby", L"Modern Standby (S0 low power idle)"},
};

}  // namespace

std::wstring_view propertyLabel(std::wstring_view key) {
    for (const Label& l : kLabels)
        if (l.key == key) return l.text;
    return key;
}

bool isPowerComponent(const Component& c) {
    return c.id.rfind(L"battery/", 0) == 0 || c.id == L"power/settings" || c.id == L"config/power-plan";
}

}  // namespace pchc::power
