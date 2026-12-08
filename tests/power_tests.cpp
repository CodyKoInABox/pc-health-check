#include "core/power/battery_info.h"
#include "core/rules/power.h"
#include "core/rules/rules.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::power;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

const Property* prop(const Component& c, const wchar_t* key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

std::wstring text(const Component& c, const wchar_t* key) {
    const Property* p = prop(c, key);
    return p ? formatValue(p->value) : L"<missing>";
}

bool unavailable(const Component& c, const wchar_t* key) {
    const Property* p = prop(c, key);
    return p && std::holds_alternative<Unavailable>(p->value);
}

BatteryInformation info(std::uint32_t design, std::uint32_t full, std::uint32_t cycles) {
    BatteryInformation i;
    i.capabilities = kBatterySystemBattery;
    i.rechargeable = true;
    i.chemistry = L"Lithium-ion";
    i.designedCapacity = design;
    i.fullChargedCapacity = full;
    i.cycleCount = cycles;
    return i;
}

BatteryStatus status(std::uint32_t state, std::uint32_t capacity, std::int32_t rate) {
    BatteryStatus s;
    s.powerState = state;
    s.capacityMwh = capacity;
    s.voltageMv = 12100;
    s.rateMw = rate;
    return s;
}

BatteryReading fullReading() {
    BatteryReading r;
    r.index = 0;
    r.information = info(50000, 40000, 312);
    r.status = status(kPowerDischarging, 20000, -9000);
    r.deviceName = std::wstring(L"DELL 4GVMP");
    r.manufacturer = std::wstring(L"SMP");
    r.serial = std::wstring(L"123456789012");
    r.manufactureDate = ManufactureDate{2022, 3, 9};
    return r;
}

std::vector<Finding> evaluate(Component c) {
    std::vector<Finding> out;
    evaluatePower(reportOf({std::move(c)}), out);
    return out;
}

}  // namespace

TEST_CASE("power: wear comes from design and full-charge capacity, never below zero") {
    CHECK(*wearPercent(50000, 40000) == 20.0);
    CHECK(*wearPercent(50000, 52000) == 0.0);
    CHECK(!wearPercent(0, 100) && !wearPercent(100, 0));
}

TEST_CASE("power: a battery component carries every fact with its unit and source") {
    const Component c = batteryComponent(fullReading());
    CHECK(c.id == L"battery/0" && c.category == Category::Battery && c.name == L"Battery: DELL 4GVMP");
    CHECK(text(c, L"battery.design_capacity_mwh") == L"50000" && prop(c, L"battery.design_capacity_mwh")->unit == L"mWh");
    CHECK(text(c, L"battery.full_charge_capacity_mwh") == L"40000");
    CHECK(text(c, L"battery.wear_pct") == L"20");
    CHECK(text(c, L"battery.charge_pct") == L"50");
    CHECK(text(c, L"battery.cycle_count") == L"312");
    CHECK(text(c, L"battery.chemistry") == L"Lithium-ion" && text(c, L"battery.manufacturer") == L"SMP");
    CHECK(text(c, L"battery.manufacture_date") == L"2022-03-09");
    CHECK(text(c, L"battery.power_source") == L"Battery power" && text(c, L"battery.state") == L"Discharging");
    CHECK(text(c, L"battery.rate_mw") == L"-9000" && text(c, L"battery.voltage_mv") == L"12100");
    for (const Property& p : c.properties) CHECK(!p.source.empty());
}

TEST_CASE("power: the serial number is masked in the report") {
    const Component c = batteryComponent(fullReading());
    CHECK(text(c, L"battery.serial") == L"********9012");
    for (const Property& p : c.properties) CHECK(formatValue(p.value).find(L"123456789012") == std::wstring::npos);
}

TEST_CASE("power: mains power and charging are told apart") {
    BatteryReading r = fullReading();
    r.status = status(kPowerOnLine | kPowerCharging, 20000, 15000);
    Component c = batteryComponent(r);
    CHECK(text(c, L"battery.power_source") == L"Mains power (plugged in)" && text(c, L"battery.state") == L"Charging");
    r.status = status(kPowerOnLine, 40000, 0);
    CHECK(text(batteryComponent(r), L"battery.state") == L"On mains power, not charging");
    r.status = status(kPowerDischarging | kPowerCritical, 500, -9000);
    CHECK(text(batteryComponent(r), L"battery.state") == L"Critically low");
}

TEST_CASE("power: failed queries become unavailable with their reasons, not zeros") {
    BatteryReading r;  // Every field default: "not collected".
    const Component c = batteryComponent(r);
    CHECK(c.name == L"Battery 1");
    for (const wchar_t* key : {L"battery.design_capacity_mwh", L"battery.wear_pct", L"battery.charge_pct", L"battery.rate_mw",
                               L"battery.manufacturer", L"battery.serial", L"battery.manufacture_date", L"battery.cycle_count"})
        CHECK(unavailable(c, key));
}

TEST_CASE("power: a battery without cycle count, rate or voltage says so") {
    BatteryReading r = fullReading();
    r.information = info(50000, 40000, 0);
    r.status = BatteryStatus{kPowerOnLine, std::nullopt, std::nullopt, std::nullopt};
    const Component c = batteryComponent(r);
    CHECK(unavailable(c, L"battery.cycle_count") && unavailable(c, L"battery.rate_mw") && unavailable(c, L"battery.voltage_mv"));
    CHECK(unavailable(c, L"battery.charge_pct") && unavailable(c, L"battery.remaining_mwh"));
    CHECK(text(c, L"battery.wear_pct") == L"20");
}

TEST_CASE("power: relative capacity units give no wear instead of a wrong one") {
    BatteryReading r = fullReading();
    r.information = info(100, 90, 10);
    r.information->capabilities |= kBatteryCapacityRelative;
    const Component c = batteryComponent(r);
    CHECK(unavailable(c, L"battery.design_capacity_mwh") && unavailable(c, L"battery.wear_pct") && unavailable(c, L"battery.remaining_mwh"));
    CHECK(prop(c, L"battery.design_capacity_mwh")->value.index() == 0);
    // The existing wear rule then reports "could not verify" with that reason.
    Report rep = reportOf({c});
    const auto findings = evaluateRules(rep);
    const Finding* f = find(findings, L"battery.wear");
    CHECK(f && f->status == Status::Unavailable);
    CHECK(f && (f->explanation + f->title).find(L"relative units") != std::wstring::npos);
}

TEST_CASE("power: the wear rule judges the real component the collector builds") {
    BatteryReading r = fullReading();
    r.information = info(50000, 18000, 400);  // 64 % wear.
    const auto findings = evaluateRules(reportOf({batteryComponent(r)}));
    const Finding* f = find(findings, L"battery.wear");
    CHECK(f && f->status == Status::Confirmed);
}

TEST_CASE("power: no battery is information, not unavailable") {
    const auto out = evaluate(noBatteryComponent(L""));
    CHECK(out.size() == 1 && out[0].ruleId == L"battery.present" && out[0].status == Status::Info);
    CHECK(out[0].title == L"No battery (desktop)");
}

TEST_CASE("power: a failed battery enumeration is unavailable, with the reason") {
    const auto out = evaluate(noBatteryComponent(L"SetupAPI could not list batteries"));
    CHECK(out.size() == 1 && out[0].status == Status::Unavailable);
    CHECK((out[0].title + out[0].explanation).find(L"could not list batteries") != std::wstring::npos);
}

TEST_CASE("power: a present battery has no presence finding") {
    const auto out = evaluate(batteryComponent(fullReading()));
    CHECK(countOf(out, L"battery.present") == 0);
}

TEST_CASE("power: charge cycles are info from 500, possible from 1000, quiet when unreported") {
    const auto cycles = [](std::uint32_t n) {
        BatteryReading r = fullReading();
        r.information = info(50000, 49000, n);
        return evaluate(batteryComponent(r));
    };
    CHECK(find(cycles(120), L"battery.cycle-count")->status == Status::Ok);
    CHECK(find(cycles(499), L"battery.cycle-count")->status == Status::Ok);
    CHECK(find(cycles(500), L"battery.cycle-count")->status == Status::Info);
    CHECK(find(cycles(999), L"battery.cycle-count")->status == Status::Info);
    const auto thousand = cycles(1000);
    const Finding* many = find(thousand, L"battery.cycle-count");
    CHECK(many && many->status == Status::Possible && many->tags.has(Tag::Wear));
    CHECK(many && many->explanation.find(L"rule of thumb") != std::wstring::npos);
    CHECK(find(cycles(0), L"battery.cycle-count") == nullptr);
}

TEST_CASE("power: settings component lists plan limits, Fast Startup and sleep states with sources") {
    PowerSettingsSnapshot s;
    s.cpuMinAcPct = 5u;
    s.cpuMaxAcPct = 100u;
    s.cpuMinDcPct = 5u;
    s.cpuMaxDcPct = 70u;
    s.fastStartup = true;
    s.hibernateFilePresent = true;
    s.sleepS1 = false;
    s.sleepS2 = false;
    s.sleepS3 = true;
    s.sleepS4 = true;
    s.modernStandby = false;
    const Component c = powerSettingsComponent(s);
    CHECK(c.id == L"power/settings" && c.category == Category::Configuration);
    CHECK(text(c, L"power.cpu_max_state_dc_pct") == L"70" && prop(c, L"power.cpu_max_state_dc_pct")->unit == L"%");
    CHECK(text(c, L"power.fast_startup") == L"Yes" && text(c, L"power.sleep_s3") == L"Yes" && text(c, L"power.sleep_s1") == L"No");
    for (const Property& p : c.properties) CHECK(!p.source.empty());
}

TEST_CASE("power: unreadable settings are unavailable with the reason") {
    PowerSettingsSnapshot s;
    s.cpuMaxAcPct = Result<std::uint32_t>::fail(L"The plan has no such setting");
    const Component c = powerSettingsComponent(s);
    CHECK(unavailable(c, L"power.cpu_max_state_ac_pct") && unavailable(c, L"power.fast_startup") && unavailable(c, L"power.sleep_s4"));
    const auto out = evaluate(c);
    CHECK(out.size() == 1 && out[0].status == Status::Unavailable && out[0].ruleId == L"power.cpu-max-state");
}

TEST_CASE("power: a processor cap on mains power is possible; 100 percent is fine") {
    const auto cap = [](std::uint32_t pct) {
        PowerSettingsSnapshot s;
        s.cpuMaxAcPct = pct;
        s.fastStartup = false;
        return evaluate(powerSettingsComponent(s));
    };
    CHECK(find(cap(100), L"power.cpu-max-state")->status == Status::Ok);
    const auto capped = cap(80);
    const Finding* f = find(capped, L"power.cpu-max-state");
    CHECK(f && f->status == Status::Possible && f->tags.has(Tag::Bottleneck) && f->title.find(L"80 %") != std::wstring::npos);
    CHECK(f && !f->recommendation.empty());
}

TEST_CASE("power: Fast Startup is info only when on") {
    const auto fs = [](bool on) {
        PowerSettingsSnapshot s;
        s.cpuMaxAcPct = 100u;
        s.fastStartup = on;
        return evaluate(powerSettingsComponent(s));
    };
    const auto on = fs(true);
    const Finding* f = find(on, L"power.fast-startup");
    CHECK(f && f->status == Status::Info);
    CHECK(find(fs(false), L"power.fast-startup") == nullptr);
}

TEST_CASE("power: the new rules are in the catalog and the power plan rule is left to the CPU facts") {
    int found = 0;
    for (const RuleInfo& r : ruleCatalog())
        for (const wchar_t* id : {L"battery.present", L"battery.cycle-count", L"power.cpu-max-state", L"power.fast-startup"})
            if (std::wstring_view(r.id) == id) ++found;
    CHECK(found == 4);
    // The settings component must not carry the keys of the existing power plan rule.
    const Component c = powerSettingsComponent(PowerSettingsSnapshot{});
    CHECK(prop(c, L"power.plan_guid") == nullptr && prop(c, L"power.on_ac") == nullptr);
}
