#include "core/power/battery_info.h"

#include <algorithm>
#include <cmath>

#include "core/rules/facts.h"
#include "core/storage/identity.h"

namespace pchc::power {
namespace {

constexpr wchar_t kSrcInfo[] = L"IOCTL_BATTERY_QUERY_INFORMATION";
constexpr wchar_t kSrcStatus[] = L"IOCTL_BATTERY_QUERY_STATUS";
constexpr wchar_t kSrcRegistry[] = L"HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Power\\HiberbootEnabled";
constexpr wchar_t kSrcCaps[] = L"GetPwrCapabilities";
constexpr wchar_t kSrcPlan[] = L"PowerReadACValueIndex / PowerReadDCValueIndex (active power plan)";

void add(Component& c, std::wstring key, Value value, std::wstring source, std::wstring unit = L"") {
    c.properties.push_back({std::move(key), std::move(value), std::move(unit), std::move(source)});
}

template <class T>
Value unavailable(const Result<T>& r) {
    return Unavailable{r.error()};
}

Value boolValue(const Result<bool>& r) { return r ? Value{*r} : unavailable(r); }

Value intValue(const Result<std::uint32_t>& r) { return r ? Value{static_cast<std::int64_t>(*r)} : unavailable(r); }

void addText(Component& c, const wchar_t* key, const Result<std::wstring>& r, const std::wstring& source, bool mask = false) {
    add(c, key, r ? Value{mask ? storage::maskSerial(*r) : *r} : unavailable(r), source);
}

std::wstring two(int n) { return (n < 10 ? L"0" : L"") + std::to_wstring(n); }

std::wstring stateText(const BatteryStatus& s) {
    if (s.powerState & kPowerCritical) return L"Critically low";
    if (s.powerState & kPowerCharging) return L"Charging";
    if (s.powerState & kPowerDischarging) return L"Discharging";
    if (s.powerState & kPowerOnLine) return L"On mains power, not charging";
    return L"Idle";
}

}  // namespace

std::wstring batteryComponentId(std::size_t index) { return std::wstring(kBatteryIdPrefix) + std::to_wstring(index); }

std::optional<double> wearPercent(std::uint32_t designMwh, std::uint32_t fullMwh) {
    if (designMwh == 0 || fullMwh == 0) return std::nullopt;
    return std::max(0.0, (static_cast<double>(designMwh) - fullMwh) * 100.0 / designMwh);
}

Component batteryComponent(const BatteryReading& r) {
    Component c;
    c.id = batteryComponentId(r.index);
    c.category = Category::Battery;
    c.name = r.deviceName ? L"Battery: " + *r.deviceName : L"Battery " + std::to_wstring(r.index + 1);
    add(c, rules::fact::kBatteryPresent, true, kSrcInfo);
    addText(c, L"battery.manufacturer", r.manufacturer, L"IOCTL_BATTERY_QUERY_INFORMATION (BatteryManufactureName)");
    addText(c, L"battery.serial", r.serial, L"IOCTL_BATTERY_QUERY_INFORMATION (BatterySerialNumber), masked", true);
    add(c, L"battery.manufacture_date",
        r.manufactureDate ? Value{std::to_wstring(r.manufactureDate->year) + L"-" + two(r.manufactureDate->month) + L"-" +
                                  two(r.manufactureDate->day)}
                          : unavailable(r.manufactureDate),
        L"IOCTL_BATTERY_QUERY_INFORMATION (BatteryManufactureDate)");

    if (!r.information) {
        const Value gone = unavailable(r.information);
        for (const wchar_t* key : {L"battery.chemistry", rules::fact::kBatteryDesignMwh, rules::fact::kBatteryFullMwh,
                                   L"battery.wear_pct", rules::fact::kBatteryCycleCount})
            add(c, key, gone, kSrcInfo);
    } else {
        const BatteryInformation& i = *r.information;
        add(c, L"battery.chemistry", i.chemistry.empty() ? Value{Unavailable{L"The battery reports no chemistry"}} : Value{i.chemistry}, kSrcInfo);
        add(c, L"battery.rechargeable", i.rechargeable, kSrcInfo);
        if (i.relativeCapacity()) {
            const Value why = Unavailable{L"The battery reports capacity in relative units, not mWh, so wear cannot be computed"};
            add(c, rules::fact::kBatteryDesignMwh, why, kSrcInfo);
            add(c, rules::fact::kBatteryFullMwh, why, kSrcInfo);
            add(c, L"battery.wear_pct", why, kSrcInfo);
        } else {
            add(c, rules::fact::kBatteryDesignMwh,
                i.designedCapacity ? Value{static_cast<std::int64_t>(i.designedCapacity)} : Value{Unavailable{L"The battery reports no design capacity"}},
                kSrcInfo, L"mWh");
            add(c, rules::fact::kBatteryFullMwh,
                i.fullChargedCapacity ? Value{static_cast<std::int64_t>(i.fullChargedCapacity)} : Value{Unavailable{L"The battery reports no full-charge capacity"}},
                kSrcInfo, L"mWh");
            const auto wear = wearPercent(i.designedCapacity, i.fullChargedCapacity);
            add(c, L"battery.wear_pct",
                wear ? Value{std::round(*wear * 10.0) / 10.0} : Value{Unavailable{L"Needs both the design and the full-charge capacity"}},
                L"computed: 1 - full-charge capacity / design capacity", L"%");
        }
        // Many batteries report 0 for "not supported"; a real count is never 0 on a used battery.
        add(c, rules::fact::kBatteryCycleCount,
            i.cycleCount ? Value{static_cast<std::int64_t>(i.cycleCount)} : Value{Unavailable{L"The battery does not report a cycle count"}},
            kSrcInfo);
    }

    if (!r.status) {
        const Value gone = unavailable(r.status);
        for (const wchar_t* key : {L"battery.power_source", L"battery.state", L"battery.charge_pct", L"battery.remaining_mwh",
                                   L"battery.rate_mw", L"battery.voltage_mv"})
            add(c, key, gone, kSrcStatus);
    } else {
        const BatteryStatus& s = *r.status;
        add(c, L"battery.power_source", std::wstring(s.powerState & kPowerOnLine ? L"Mains power (plugged in)" : L"Battery power"), kSrcStatus);
        add(c, L"battery.state", stateText(s), kSrcStatus);
        const bool relative = r.information && r.information->relativeCapacity();
        if (s.capacityMwh && r.information && !relative && r.information->fullChargedCapacity > 0) {
            add(c, L"battery.charge_pct",
                std::round(std::min(100.0, *s.capacityMwh * 100.0 / r.information->fullChargedCapacity) * 10.0) / 10.0,
                L"computed: remaining / full-charge capacity", L"%");
        } else {
            add(c, L"battery.charge_pct", Unavailable{L"Needs the remaining and the full-charge capacity in mWh"}, kSrcStatus, L"%");
        }
        add(c, L"battery.remaining_mwh",
            s.capacityMwh && !relative ? Value{static_cast<std::int64_t>(*s.capacityMwh)} : Value{Unavailable{L"The battery does not report its remaining charge in mWh"}},
            kSrcStatus, L"mWh");
        // Positive while charging, negative while discharging; zero when idle.
        add(c, L"battery.rate_mw", s.rateMw ? Value{static_cast<std::int64_t>(*s.rateMw)} : Value{Unavailable{L"The battery does not report its charge or discharge rate"}},
            kSrcStatus, L"mW");
        add(c, L"battery.voltage_mv", s.voltageMv ? Value{static_cast<std::int64_t>(*s.voltageMv)} : Value{Unavailable{L"The battery does not report its voltage"}},
            kSrcStatus, L"mV");
    }
    return c;
}

Component noBatteryComponent(const std::wstring& enumerationError) {
    Component c;
    c.id = std::wstring(kBatteryIdPrefix) + L"none";
    c.category = Category::Battery;
    c.name = L"Battery";
    if (enumerationError.empty())
        add(c, rules::fact::kBatteryPresent, false, L"SetupAPI battery device interface (GUID_DEVICE_BATTERY)");
    else
        add(c, rules::fact::kBatteryPresent, Unavailable{enumerationError}, L"SetupAPI battery device interface (GUID_DEVICE_BATTERY)");
    return c;
}

Component powerSettingsComponent(const PowerSettingsSnapshot& s) {
    Component c;
    c.id = std::wstring(kPowerSettingsId);
    c.category = Category::Configuration;
    c.name = L"Power settings";
    add(c, L"power.cpu_min_state_ac_pct", intValue(s.cpuMinAcPct), kSrcPlan, L"%");
    add(c, rules::fact::kPowerCpuMaxAcPct, intValue(s.cpuMaxAcPct), kSrcPlan, L"%");
    add(c, L"power.cpu_min_state_dc_pct", intValue(s.cpuMinDcPct), kSrcPlan, L"%");
    add(c, L"power.cpu_max_state_dc_pct", intValue(s.cpuMaxDcPct), kSrcPlan, L"%");
    add(c, rules::fact::kPowerFastStartup, boolValue(s.fastStartup), kSrcRegistry);
    add(c, L"power.hibernate_enabled", boolValue(s.hibernateFilePresent), kSrcCaps);
    add(c, L"power.sleep_s1", boolValue(s.sleepS1), kSrcCaps);
    add(c, L"power.sleep_s2", boolValue(s.sleepS2), kSrcCaps);
    add(c, L"power.sleep_s3", boolValue(s.sleepS3), kSrcCaps);
    add(c, L"power.sleep_s4", boolValue(s.sleepS4), kSrcCaps);
    add(c, L"power.modern_standby", boolValue(s.modernStandby), kSrcCaps);
    return c;
}

}  // namespace pchc::power
