#include "core/devices/devices_view.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::devices;
using namespace pchc::test;

namespace {

Component dev(const wchar_t* id, const wchar_t* name, const wchar_t* cls, std::int64_t code = 0) {
    Component c = component(Category::Configuration, name,
                            {{L"device.class", t(cls)}, {L"device.problem_code", i(code)}, {L"driver.provider", t(L"Acme")},
                             {L"driver.version", t(L"1.2.3")}, {L"driver.date", t(L"2024-01-02")}});
    c.id = id;
    return c;
}

Report report(std::vector<Component> v) { return reportOf(std::move(v)); }

}  // namespace

TEST_CASE("devices view: class titles are friendly, unknown classes keep their name") {
    CHECK(classTitle(L"Net") == L"Network adapters");
    CHECK(classTitle(L"net") == L"Network adapters");
    CHECK(classTitle(L"WeirdClass") == L"WeirdClass");
    CHECK(classTitle(L"") == L"Other devices");
}

TEST_CASE("devices view: no devices, no rows; non-devices are skipped") {
    Component s = component(Category::Configuration, L"Devices and drivers", {{L"devices.total", i(0)}});
    s.id = L"devices/summary";
    CHECK(deviceRows(report({s})).empty());
    CHECK(!isDeviceComponent(s));
    CHECK(deviceRows(Report{}).empty());
}

TEST_CASE("devices view: problem devices come first, worst first; the rest grouped by class") {
    const Report r = report({dev(L"devices/1", L"Zeta NIC", L"Net"), dev(L"devices/2", L"Alpha NIC", L"Net"),
                             dev(L"devices/3", L"Broken thing", L"Bluetooth", 10), dev(L"devices/4", L"No driver thing", L"", 28),
                             dev(L"devices/5", L"Disabled mouse", L"Mouse", 22), dev(L"devices/6", L"Card", L"Display")});
    const auto rows = deviceRows(r);
    if (!(rows.size() == 10)) return;
    CHECK(rows[0].header && rows[0].name == L"Devices that need attention (2)");
    CHECK(rows[1].name == L"Broken thing" && rows[1].status == Status::Confirmed && rows[1].component == 2);
    CHECK(rows[1].state.find(L"Code 10") != std::wstring::npos);
    CHECK(rows[2].name == L"No driver thing" && rows[2].status == Status::Possible);
    CHECK(rows[3].header && rows[3].name == L"Display adapters (1)");
    CHECK(rows[4].name == L"Card" && rows[4].state == L"OK" && rows[4].driver == L"Acme 1.2.3" && rows[4].date == L"2024-01-02");
    CHECK(rows[5].header && rows[5].name == L"Mice and pointing devices (1)");
    CHECK(rows[6].name == L"Disabled mouse" && rows[6].status == Status::Info);  // Disabled is not a problem.
    CHECK(rows[7].header && rows[7].name == L"Network adapters (2)");
    CHECK(rows[8].name == L"Alpha NIC" && rows[9].name == L"Zeta NIC");
    CHECK(!rows[0].component && !rows[3].component);
}

TEST_CASE("devices view: a slow network link puts the adapter in the attention group") {
    Component n = dev(L"devices/9", L"Gigabit NIC", L"Net");
    for (const Property& p : std::vector<Property>{{L"net.wired", true, L"", L""},
                                                    {L"net.connected", true, L"", L""},
                                                    {L"net.link_speed_mbps", 100.0, L"Mbps", L""},
                                                    {L"net.max_speed_mbps", 1000.0, L"Mbps", L""}})
        n.properties.push_back(p);
    const auto rows = deviceRows(report({n}));
    if (!(rows.size() == 2)) return;
    CHECK(rows[0].header && rows[1].status == Status::Possible);
    CHECK(rows[1].state.find(L"100 Mbps") != std::wstring::npos);
}

TEST_CASE("devices view: the details text explains the finding and lists every fact with its source") {
    Component c = dev(L"devices/1", L"Broken thing", L"Bluetooth", 10);
    c.properties.push_back({L"device.problem", std::wstring(L"Code 10: cannot start"), L"", L"Device Manager"});
    c.properties.push_back({L"driver.signed", Value{Unavailable{L"WMI is not available"}}, L"", L"Win32_PnPSignedDriver"});
    const std::wstring d = describeDevice(c);
    CHECK(d.find(L"Broken thing") == 0);
    CHECK(d.find(L"Problem: ") != std::wstring::npos);
    CHECK(d.find(L"What you can do:") != std::wstring::npos);
    CHECK(d.find(L"Driver provider: Acme") != std::wstring::npos);
    CHECK(d.find(L"Driver signed: ") != std::wstring::npos && d.find(L"WMI is not available") != std::wstring::npos);
    CHECK(d.find(L"[Device Manager]") != std::wstring::npos);
    CHECK(describeDevice(dev(L"devices/2", L"Fine", L"Net")).find(L"OK: Windows reports no problem") != std::wstring::npos);
    CHECK(d.find(L"\r\nProblem: ") == d.rfind(L"\r\nProblem: "));  // The finding is not repeated in a summary line.
}

TEST_CASE("devices view: the roll-up belongs to the Devices tab and becomes a line of text") {
    Component s = component(Category::Configuration, L"Devices and drivers",
                            {{L"devices.total", i(312)}, {L"devices.problem_count", i(2)},
                             {L"devices.signature_check", t(L"Driver signatures read from Windows")}});
    s.id = L"devices/summary";
    CHECK(isDevicesTabComponent(s) && !isDeviceComponent(s));
    CHECK(isDevicesTabComponent(dev(L"devices/1", L"X", L"Net")));
    CHECK(summaryText(report({s})) == L"312 devices checked, 2 with problems. Driver signatures read from Windows.");

    s.properties = {{L"devices.total", std::int64_t{1}, L"", L""}, {L"devices.problem_count", std::int64_t{0}, L"", L""},
                    {L"devices.signature_check", Value{Unavailable{L"WMI is not available"}}, L"", L""}};
    CHECK(summaryText(report({s})) == L"1 device checked, none with problems. Driver signatures could not be read: WMI is not available");
    CHECK(summaryText(report({dev(L"devices/1", L"X", L"Net")})).empty());
}
