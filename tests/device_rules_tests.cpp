#include "core/rules/devices.h"
#include "rules_test_support.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;
using namespace pchc::test;

namespace {

std::vector<Finding> evaluate(Component c) {
    std::vector<Finding> out;
    evaluateDevices(reportOf({std::move(c)}), out);
    return out;
}

Component device(std::initializer_list<Kv> facts) { return component(Category::Configuration, L"Test device", facts); }

Finding only(std::vector<Finding> v) {
    CHECK(v.size() == 1);
    return v.empty() ? Finding{} : v.front();
}

}  // namespace

TEST_CASE("devices: no problem code means no finding for the device") {
    CHECK(evaluate(device({{fact::kDeviceProblemCode, i(0)}, {fact::kDeviceClass, t(L"Net")}})).empty());
    CHECK(evaluate(device({})).empty());
}

TEST_CASE("devices: a disabled device (code 22) is info, never a problem") {
    const Finding f = only(evaluate(device({{fact::kDeviceProblemCode, i(22)}, {fact::kDeviceClass, t(L"Net")}})));
    CHECK(f.ruleId == L"devices.problem-code" && f.status == Status::Info);
    CHECK(f.title.find(L"disabled") != std::wstring::npos && f.title.find(L"Code 22") != std::wstring::npos);
    CHECK(f.recommendation.find(L"Enable") != std::wstring::npos);
}

TEST_CASE("devices: codes that mean the device does not work are confirmed with evidence") {
    const Finding f = only(evaluate(device({{fact::kDeviceProblemCode, i(10)}, {fact::kDeviceClass, t(L"Net")}})));
    CHECK(f.status == Status::Confirmed && f.title.find(L"Code 10") != std::wstring::npos);
    CHECK(f.evidence.size() >= 2);  // The code and the class.
    CHECK(!f.recommendation.empty());
    CHECK(only(evaluate(device({{fact::kDeviceProblemCode, i(43)}}))).status == Status::Confirmed);
}

TEST_CASE("devices: incomplete situations are possible; unknown codes say so") {
    CHECK(only(evaluate(device({{fact::kDeviceProblemCode, i(14)}}))).status == Status::Possible);
    const Finding f = only(evaluate(device({{fact::kDeviceProblemCode, i(777)}})));
    CHECK(f.status == Status::Possible && f.explanation.find(L"no description") != std::wstring::npos);
}

TEST_CASE("devices: code 28 is reported by the no-driver rule, as possible") {
    const Finding f = only(evaluate(device({{fact::kDeviceProblemCode, i(28)}, {fact::kDeviceClass, t(L"Unknown")}})));
    CHECK(f.ruleId == L"devices.no-driver" && f.status == Status::Possible);
    CHECK(f.explanation.find(L"\"Unknown\"") != std::wstring::npos);
}

TEST_CASE("devices: USB code 43 gets USB-specific advice") {
    const Finding usb = only(evaluate(device({{fact::kDeviceProblemCode, i(43)}, {fact::kDeviceBus, t(L"USB")}})));
    CHECK(usb.recommendation.find(L"cable") != std::wstring::npos && usb.explanation.find(L"USB device") != std::wstring::npos);
    const Finding pci = only(evaluate(device({{fact::kDeviceProblemCode, i(43)}, {fact::kDeviceBus, t(L"PCI")}})));
    CHECK(pci.explanation.find(L"USB") == std::wstring::npos);
}

TEST_CASE("devices: an unreadable problem code is could-not-verify with the reason") {
    const Finding f = only(evaluate(device({{fact::kDeviceProblemCode, Value{Unavailable{L"The device node was not found"}}}})));
    CHECK(f.status == Status::Unavailable);
    CHECK(f.explanation.find(L"not found") != std::wstring::npos || f.title.find(L"not found") != std::wstring::npos);
}

TEST_CASE("devices: old vendor drivers in key classes are possible, never confirmed") {
    const auto at = [](const wchar_t* cls, double days) {
        return evaluate(device({{fact::kDeviceClass, t(cls)}, {fact::kDriverAgeDays, d(days)}}));
    };
    CHECK(at(L"Net", 1000).empty());
    CHECK(at(L"Net", 1826).empty());
    const Finding f = only(at(L"Net", 1827));
    CHECK(f.status == Status::Possible && f.ruleId == L"devices.driver-age" && f.tags.has(Tag::Maintenance));
    CHECK(f.title.find(L"network driver is 5 years old") != std::wstring::npos);
    CHECK(only(at(L"HDC", 4000)).title.find(L"storage controller") != std::wstring::npos);
    CHECK(only(at(L"USB", 4000)).title.find(L"USB driver") != std::wstring::npos);
    CHECK(only(at(L"System", 4000)).title.find(L"chipset") != std::wstring::npos);
    CHECK(only(at(L"SCSIAdapter", 4000)).status == Status::Possible);
}

TEST_CASE("devices: display drivers and other classes are not judged for age (the graphics checks own that)") {
    CHECK(evaluate(device({{fact::kDeviceClass, t(L"Display")}, {fact::kDriverAgeDays, d(5000)}})).empty());
    CHECK(evaluate(device({{fact::kDeviceClass, t(L"Mouse")}, {fact::kDriverAgeDays, d(5000)}})).empty());
    CHECK(evaluate(device({{fact::kDriverAgeDays, d(5000)}})).empty());  // No class: no verdict.
}

TEST_CASE("devices: unsigned drivers are possible; signed ones and code 52 add nothing") {
    const Finding f = only(evaluate(device({{fact::kDriverSigned, b(false)}})));
    CHECK(f.ruleId == L"devices.driver-unsigned" && f.status == Status::Possible && f.tags.has(Tag::Security));
    CHECK(evaluate(device({{fact::kDriverSigned, b(true)}})).empty());
    const auto both = evaluate(device({{fact::kDriverSigned, b(false)}, {fact::kDeviceProblemCode, i(52)}}));
    CHECK(both.size() == 1 && both[0].ruleId == L"devices.problem-code" && both[0].status == Status::Confirmed);
}

TEST_CASE("devices: a gigabit NIC linked at 100 Mbps is possible, with different advice when the speed is forced") {
    const auto nic = [](double link, bool forced, const wchar_t* duplex) {
        return evaluate(device({{fact::kNetWired, b(true)},        {fact::kNetConnected, b(true)},
                                {fact::kNetLinkSpeedMbps, d(link)}, {fact::kNetMaxSpeedMbps, d(1000)},
                                {fact::kNetDuplex, t(duplex)},      {fact::kNetSpeedForced, b(forced)}}));
    };
    const Finding slow = only(nic(100, false, L"Full"));
    CHECK(slow.status == Status::Possible && slow.tags.has(Tag::Bottleneck));
    CHECK(slow.title == L"The network link runs at 100 Mbps, the adapter can do 1 Gbps");
    CHECK(slow.recommendation.find(L"cable") != std::wstring::npos);
    const Finding forced = only(nic(100, true, L"Full"));
    CHECK(forced.recommendation.find(L"Auto Negotiation") != std::wstring::npos);
    const Finding ok = only(nic(1000, false, L"Full"));
    CHECK(ok.status == Status::Ok && ok.title.find(L"top speed") != std::wstring::npos);
    const Finding half = only(nic(1000, false, L"Half"));
    CHECK(half.status == Status::Possible && half.title.find(L"half duplex") != std::wstring::npos);
    CHECK(only(nic(100, false, L"Half")).title.find(L"(half duplex)") != std::wstring::npos);
}

TEST_CASE("devices: links that are down, wireless or of unknown capability are handled honestly") {
    CHECK(evaluate(device({{fact::kNetWired, b(true)}, {fact::kNetConnected, b(false)}})).empty());
    CHECK(evaluate(device({{fact::kNetWired, b(false)}, {fact::kNetConnected, b(true)}, {fact::kNetLinkSpeedMbps, d(54)}})).empty());
    const Finding f = only(evaluate(device({{fact::kNetWired, b(true)}, {fact::kNetConnected, b(true)},
                                            {fact::kNetLinkSpeedMbps, d(1000)},
                                            {fact::kNetMaxSpeedMbps, Value{Unavailable{L"The driver does not list the speeds it supports"}}}})));
    CHECK(f.status == Status::Unavailable);
    CHECK(f.explanation.find(L"does not list") != std::wstring::npos || f.title.find(L"does not list") != std::wstring::npos);
}

TEST_CASE("devices: the roll-up is ok when nothing is wrong, silent when devices have problems") {
    Component s = component(Category::Configuration, L"Devices and drivers",
                            {{fact::kDevicesTotal, i(312)}, {fact::kDevicesProblemCount, i(0)},
                             {fact::kDevicesSignatureCheck, t(L"Driver signatures read from Windows")}});
    const Finding f = only(evaluate(s));
    CHECK(f.ruleId == L"devices.overall" && f.status == Status::Ok && f.title.find(L"312 devices") != std::wstring::npos);
    s = component(Category::Configuration, L"Devices and drivers",
                  {{fact::kDevicesTotal, i(312)}, {fact::kDevicesProblemCount, i(2)},
                   {fact::kDevicesSignatureCheck, t(L"Driver signatures read from Windows")}});
    CHECK(evaluate(s).empty());
    s = component(Category::Configuration, L"Devices and drivers",
                  {{fact::kDevicesTotal, i(5)}, {fact::kDevicesProblemCount, i(0)},
                   {fact::kDevicesSignatureCheck, Value{Unavailable{L"WMI is not available"}}}});
    const auto out = evaluate(s);
    CHECK(out.size() == 2 && countOf(out, L"devices.overall") == 2);
}

TEST_CASE("devices: every emitted rule id is in the rule table") {
    std::vector<Finding> all;
    for (const auto& c : {device({{fact::kDeviceProblemCode, i(28)}}), device({{fact::kDeviceProblemCode, i(10)}}),
                          device({{fact::kDeviceClass, t(L"Net")}, {fact::kDriverAgeDays, d(3000)}}),
                          device({{fact::kDriverSigned, b(false)}}),
                          device({{fact::kNetWired, b(true)}, {fact::kNetConnected, b(true)}, {fact::kNetLinkSpeedMbps, d(100)},
                                  {fact::kNetMaxSpeedMbps, d(1000)}}),
                          device({{fact::kDevicesTotal, i(1)}, {fact::kDevicesProblemCount, i(0)}})}) {
        const auto out = evaluate(c);
        all.insert(all.end(), out.begin(), out.end());
    }
    CHECK(all.size() == 6);
    for (const Finding& f : all) {
        bool known = false;
        for (const RuleInfo& r : deviceRules()) known = known || f.ruleId == r.id;
        CHECK(known);
    }
}
