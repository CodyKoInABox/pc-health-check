#include <cwctype>
#include <string>

#include "core/devices/device_info.h"
#include "core/rules/facts.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::devices;

namespace {

constexpr std::int64_t kNow = 1'796'000'000'000;  // 2026-11-30 UTC
constexpr std::int64_t kDay = 86'400'000;

const Property* find(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}
template <class T>
bool is(const Component& c, std::wstring_view key, const T& expected) {
    const Property* p = find(c, key);
    if (!p) return false;
    const T* v = std::get_if<T>(&p->value);
    return v && *v == expected;
}
bool unavailableWith(const Component& c, std::wstring_view key, std::wstring_view part) {
    const Property* p = find(c, key);
    if (!p) return false;
    const auto* u = std::get_if<Unavailable>(&p->value);
    return u && u->reason.find(part) != std::wstring::npos;
}

DeviceSnapshot nic() {
    DeviceSnapshot d;
    d.instanceId = L"PCI\\VEN_10EC&DEV_8168&SUBSYS_1234&REV_15\\4&2B3C4D5E&0&00E4";
    d.className = L"Net";
    d.name = L"Realtek PCIe GbE Family Controller";
    d.manufacturer = L"Realtek";
    d.hardwareIds = {L"PCI\\VEN_10EC&DEV_8168&SUBSYS_816810EC&REV_15", L"PCI\\VEN_10EC&DEV_8168"};
    d.enumerator = L"PCI";
    d.problemCode = std::uint32_t{0};
    d.driverProvider = L"Realtek";
    d.driverVersion = L"10.68.1004.2023";
    d.infName = L"oem42.inf";
    d.driverDateUnixMs = kNow - 400 * kDay;
    return d;
}

}  // namespace

TEST_CASE("device component: identity, driver facts and privacy-safe id") {
    const Component c = deviceComponent(nic(), kNow);
    CHECK(c.name == L"Realtek PCIe GbE Family Controller");
    CHECK(c.category == Category::Configuration);
    CHECK(c.id.rfind(L"devices/", 0) == 0 && c.id.size() == 8 + 16);
    CHECK(c.id.find(L"4&2B3C") == std::wstring::npos);  // The instance id is never printed.
    CHECK(is(c, L"device.class", std::wstring(L"Net")));
    CHECK(is(c, L"device.bus", std::wstring(L"PCI")));
    CHECK(is(c, L"device.hardware_id", std::wstring(L"PCI\\VEN_10EC&DEV_8168&SUBSYS_816810EC&REV_15")));
    CHECK(is(c, L"device.problem_code", std::int64_t{0}));
    CHECK(!find(c, L"device.problem"));
    CHECK(is(c, L"driver.provider", std::wstring(L"Realtek")));
    CHECK(is(c, L"driver.inf", std::wstring(L"oem42.inf")));
    CHECK(is(c, L"driver.age_days", std::int64_t{400}));
    CHECK(is(c, L"driver.date", std::wstring(L"2025-10-26")));
    CHECK(!find(c, L"driver.signed") && !find(c, L"net.wired"));
}

TEST_CASE("device component: the id is stable, case-insensitive and differs between devices") {
    DeviceSnapshot a = nic(), b = nic();
    b.instanceId = a.instanceId;
    for (wchar_t& ch : b.instanceId) ch = static_cast<wchar_t>(std::towupper(ch));
    CHECK(deviceComponentId(a.instanceId) == deviceComponentId(b.instanceId));
    CHECK(deviceComponentId(L"USB\\VID_1&PID_2\\A") != deviceComponentId(L"USB\\VID_1&PID_2\\B"));
}

TEST_CASE("device component: inbox drivers get no age; implausible dates are not ages") {
    DeviceSnapshot d = nic();
    d.driverProvider = L"Microsoft";
    d.driverDateUnixMs = kNow - 4000 * kDay;
    CHECK(!find(deviceComponent(d, kNow), L"driver.age_days"));
    CHECK(find(deviceComponent(d, kNow), L"driver.date"));  // Still shown.
    d.driverProvider = L"Intel Corporation";
    d.driverDateUnixMs = 0;  // 1970 placeholder.
    const Component c = deviceComponent(d, kNow);
    CHECK(!find(c, L"driver.age_days"));
    CHECK(unavailableWith(c, L"driver.date", L"no usable date"));
    d.driverDateUnixMs = kNow + kDay;  // Future.
    CHECK(!find(deviceComponent(d, kNow), L"driver.age_days"));
    CHECK(driverAgeDays(kNow - kDay / 2, kNow) == std::int64_t{0});
    CHECK(!driverAgeDays(std::nullopt, kNow));
}

TEST_CASE("device component: no driver is explained, problem text is added") {
    DeviceSnapshot d = nic();
    d.problemCode = std::uint32_t{28};
    d.driverProvider.clear();
    d.driverVersion.clear();
    d.infName.clear();
    d.driverDateUnixMs.reset();
    const Component c = deviceComponent(d, kNow);
    CHECK(is(c, L"device.problem_code", std::int64_t{28}));
    CHECK(is(c, L"device.problem", std::wstring(L"Code 28: No driver is installed for the device")));
    CHECK(unavailableWith(c, L"driver.provider", L"No driver is installed"));
    CHECK(unavailableWith(c, L"driver.inf", L"No driver is installed"));
    d.problemCode = std::uint32_t{0};
    CHECK(unavailableWith(deviceComponent(d, kNow), L"driver.version", L"no driver information"));
}

TEST_CASE("device component: an unreadable problem code stays unavailable with its reason") {
    DeviceSnapshot d = nic();
    d.problemCode = Result<std::uint32_t>::fail(L"The device node was not found (0x0D)");
    CHECK(unavailableWith(deviceComponent(d, kNow), L"device.problem_code", L"not found"));
}

TEST_CASE("device component: signature facts") {
    DeviceSnapshot d = nic();
    d.signature = DriverSignature{true, L"Microsoft Windows Hardware Compatibility Publisher"};
    Component c = deviceComponent(d, kNow);
    CHECK(is(c, L"driver.signed", true));
    CHECK(is(c, L"driver.signer", std::wstring(L"Microsoft Windows Hardware Compatibility Publisher")));
    d.signature = DriverSignature{false, L""};
    c = deviceComponent(d, kNow);
    CHECK(is(c, L"driver.signed", false) && !find(c, L"driver.signer"));
}

TEST_CASE("device privacy: Bluetooth names and addresses") {
    DeviceSnapshot d = nic();
    d.enumerator = L"BTHENUM";
    d.className = L"Bluetooth";
    d.name = L"Ana's earbuds";
    d.hardwareIds = {L"BTHENUM\\DEV_AABBCCDDEEFF"};
    const Component c = deviceComponent(d, kNow);
    CHECK(c.name == L"Bluetooth device (Bluetooth)");
    CHECK(is(c, L"device.hardware_id", std::wstring(L"BTHENUM\\DEV_AABBCCXXXXXX")));
    d.enumerator = L"BTH";
    d.name = L"Microsoft Bluetooth Enumerator";
    CHECK(deviceComponent(d, kNow).name == L"Microsoft Bluetooth Enumerator");
    CHECK(maskHardwareId(L"BTHLE\\DEV_001122334455&VID&0001004C") == L"BTHLE\\DEV_001122XXXXXX&VID&0001004C");
    CHECK(maskHardwareId(L"BTHENUM\\DEV_001122") == L"BTHENUM\\DEV_001122");  // Too short to be an address.
    CHECK(maskHardwareId(L"USB\\VID_046D&PID_C52B") == L"USB\\VID_046D&PID_C52B");
}

TEST_CASE("device naming without a name") {
    DeviceSnapshot d;
    CHECK(displayName(d) == L"Unnamed device");
    d.className = L"USB";
    CHECK(displayName(d) == L"Unnamed USB device");
    const Component c = deviceComponent(d, kNow);
    CHECK(unavailableWith(c, L"device.manufacturer", L"no manufacturer"));
    CHECK(unavailableWith(c, L"device.hardware_id", L"no hardware id"));
    CHECK(unavailableWith(c, L"device.problem_code", L"not collected"));
}

TEST_CASE("device category by class") {
    CHECK(categoryForClass(L"Display") == Category::Graphics);
    CHECK(categoryForClass(L"DiskDrive") == Category::Storage);
    CHECK(categoryForClass(L"SCSIAdapter") == Category::Storage);
    CHECK(categoryForClass(L"hdc") == Category::Storage);
    CHECK(categoryForClass(L"Processor") == Category::Processor);
    CHECK(categoryForClass(L"Battery") == Category::Battery);
    CHECK(categoryForClass(L"Net") == Category::Configuration);
    CHECK(categoryForClass(L"") == Category::Configuration);
}

TEST_CASE("network facts: connected wired adapter below what the driver offers") {
    DeviceSnapshot d = nic();
    NetworkSnapshot n;
    n.wired = n.connected = true;
    n.linkSpeedMbps = std::uint64_t{100};
    n.maxSpeedMbps = std::uint64_t{1000};
    n.duplex = NetworkSnapshot::Duplex::Full;
    n.speedForced = false;
    d.network = n;
    const Component c = deviceComponent(d, kNow);
    CHECK(is(c, L"net.wired", true) && is(c, L"net.connected", true));
    CHECK(is(c, L"net.link_speed_mbps", std::int64_t{100}));
    CHECK(is(c, L"net.max_speed_mbps", std::int64_t{1000}));
    CHECK(is(c, L"net.duplex", std::wstring(L"Full")));
    CHECK(is(c, L"net.speed_forced", false));
}

TEST_CASE("network facts: disconnected adapters have no speed facts; unknown capability keeps the reason") {
    DeviceSnapshot d = nic();
    NetworkSnapshot n;
    n.wired = true;
    n.connected = false;
    d.network = n;
    Component c = deviceComponent(d, kNow);
    CHECK(is(c, L"net.connected", false) && !find(c, L"net.link_speed_mbps") && !find(c, L"net.max_speed_mbps"));

    n.connected = true;
    n.linkSpeedMbps = std::uint64_t{1000};
    n.maxSpeedMbps = Result<std::uint64_t>::fail(L"The driver does not list the speeds it supports");
    d.network = n;
    c = deviceComponent(d, kNow);
    CHECK(unavailableWith(c, L"net.max_speed_mbps", L"does not list"));
    CHECK(is(c, L"net.duplex", std::wstring(L"Unknown")) && !find(c, L"net.speed_forced"));

    n.wired = false;  // Wi-Fi: capability is not judged.
    d.network = n;
    CHECK(!find(deviceComponent(d, kNow), L"net.max_speed_mbps"));
}

TEST_CASE("driver speed options: text first, standard values as fallback") {
    using Opts = std::vector<std::pair<std::wstring, std::wstring>>;
    CHECK(maxSpeedFromOptions(Opts{{L"0", L"Auto Negotiation"}, {L"1", L"10 Mbps Half Duplex"}, {L"2", L"10 Mbps Full Duplex"},
                                   {L"3", L"100 Mbps Half Duplex"}, {L"4", L"100 Mbps Full Duplex"},
                                   {L"6", L"1.0 Gbps Full Duplex"}}) == std::uint64_t{1000});
    CHECK(maxSpeedFromOptions(Opts{{L"0", L"Auto"}, {L"4", L"100 Mbps Full Duplex"}}) == std::uint64_t{100});
    CHECK(maxSpeedFromOptions(Opts{{L"0", L"Auto Negotiation"}, {L"7", L"2.5 Gbps Full Duplex"}, {L"6", L"1 Gbps Full Duplex"}}) ==
          std::uint64_t{2500});
    CHECK(maxSpeedFromOptions(Opts{{L"8", L"10 Gbps Full Duplex"}, {L"4", L"100 Mbps"}}) == std::uint64_t{10000});
    CHECK(maxSpeedFromOptions(Opts{{L"0", L"Auto"}, {L"6", L"2,5 Gbit/s"}}) == std::uint64_t{1000});  // Falls back to value 6.
    CHECK(maxSpeedFromOptions(Opts{{L"6", L"Gigabit Full"}}) == std::uint64_t{1000});                 // Standard value only.
    CHECK(maxSpeedFromOptions(Opts{{L"0", L"Auto Negotiation"}, {L"9", L"Something"}}) == std::nullopt);
    CHECK(maxSpeedFromOptions({}) == std::nullopt);
    CHECK(maxSpeedFromOptions(Opts{{L"2", L"IEEE 802.3u 10Mbps"}}) == std::uint64_t{10});
}

TEST_CASE("summary component") {
    const Component ok = summaryComponent({312, 2}, L"");
    CHECK(ok.id == L"devices/summary" && is(ok, L"devices.total", std::int64_t{312}));
    CHECK(is(ok, L"devices.problem_count", std::int64_t{2}));
    CHECK(is(ok, L"devices.signature_check", std::wstring(L"Driver signatures read from Windows")));
    CHECK(unavailableWith(summaryComponent({1, 0}, L"WMI is not available"), L"devices.signature_check", L"WMI"));
}

TEST_CASE("devices: adapter rows become link state; only physical Ethernet counts as wired") {
    NetAdapterRow row;
    row.physicalMedium = std::int64_t{14};
    row.isVirtual = false;
    row.mediaState = std::int64_t{1};
    row.fullDuplex = true;
    row.speedBitsPerSecond = std::uint64_t{100000000};
    NetworkSnapshot n = networkFromAdapter(row);
    CHECK(n.wired && n.connected && n.linkSpeedMbps && *n.linkSpeedMbps == 100 && n.duplex == NetworkSnapshot::Duplex::Full);

    row.fullDuplex = false;
    CHECK(networkFromAdapter(row).duplex == NetworkSnapshot::Duplex::Half);
    row.fullDuplex = Result<bool>::fail(L"not reported");
    CHECK(networkFromAdapter(row).duplex == NetworkSnapshot::Duplex::Unknown);

    row.isVirtual = true;  // A virtual switch port is not a cable.
    CHECK(!networkFromAdapter(row).wired);
    row.isVirtual = false;
    row.physicalMedium = std::int64_t{9};  // Native 802.11.
    CHECK(!networkFromAdapter(row).wired);
    row.physicalMedium = Result<std::int64_t>::fail(L"missing");
    CHECK(!networkFromAdapter(row).wired);  // Unknown medium is not assumed to be Ethernet.

    row.physicalMedium = std::int64_t{14};
    row.mediaState = std::int64_t{2};
    n = networkFromAdapter(row);
    CHECK(n.wired && !n.connected && !n.linkSpeedMbps);

    row.mediaState = std::int64_t{1};
    row.speedBitsPerSecond = std::uint64_t{0};
    CHECK(!networkFromAdapter(row).linkSpeedMbps);
    row.speedBitsPerSecond = Result<std::uint64_t>::fail(L"The provider returned no value");
    CHECK(networkFromAdapter(row).linkSpeedMbps.error() == L"The provider returned no value");
    row.speedBitsPerSecond = std::uint64_t{1000000000};
    CHECK(*networkFromAdapter(row).linkSpeedMbps == 1000);
}
