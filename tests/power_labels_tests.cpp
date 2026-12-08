#include "core/power/battery_info.h"
#include "core/power/labels.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::power;

TEST_CASE("power labels: every key the components emit has a label") {
    BatteryReading r;
    r.information = BatteryInformation{};
    r.status = BatteryStatus{};
    std::vector<Component> all{batteryComponent(r), noBatteryComponent(L""), powerSettingsComponent(PowerSettingsSnapshot{})};
    for (const Component& c : all)
        for (const Property& p : c.properties) CHECK(propertyLabel(p.key) != p.key);
}

TEST_CASE("power labels: unknown keys come back unchanged, the power plan keys are labelled") {
    CHECK(propertyLabel(L"nothing.here") == L"nothing.here");
    CHECK(propertyLabel(L"power.plan_name") == L"Active power plan");
    CHECK(propertyLabel(L"power.on_ac") != L"power.on_ac");
}

TEST_CASE("power labels: the tab lists batteries, settings and the power plan, not other components") {
    const auto c = [](const wchar_t* id) { Component x; x.id = id; return x; };
    CHECK(isPowerComponent(c(L"battery/0")) && isPowerComponent(c(L"battery/none")));
    CHECK(isPowerComponent(c(L"power/settings")) && isPowerComponent(c(L"config/power-plan")));
    CHECK(!isPowerComponent(c(L"cpu/0")) && !isPowerComponent(c(L"devices/summary")) && !isPowerComponent(c(L"storage/disk0")));
}
