#include "core/rules/devices.h"

#include <cmath>

#include "core/devices/problem_codes.h"
#include "core/rules/thresholds.h"
#include "core/text.h"

namespace pchc::rules {
namespace {

constexpr Category Cfg = Category::Configuration;

constexpr RuleInfo kRules[] = {
    {L"devices.problem-code", Cfg, L"Device Manager problem codes", L"device.problem_code",
     L"Code Windows says means the device does not work = confirmed; incomplete or transient = possible; "
     L"disabled by user or firmware = info",
     L"Microsoft, Device Manager error codes (CM_PROB_*); see src/core/devices/problem_codes.cpp"},
    {L"devices.no-driver", Cfg, L"Devices with no driver installed", L"device.problem_code, device.class",
     L"Problem code 28 = possible problem", L"Microsoft, Device Manager error code 28 (CM_PROB_FAILED_INSTALL)"},
    {L"devices.driver-age", Cfg, L"Old vendor drivers for key device classes",
     L"driver.age_days, device.class",
     L">= 5 years old for network, storage, USB or chipset devices = possible; Microsoft inbox drivers and "
     L"graphics (see the graphics checks) are not judged",
     L"Heuristic"},
    {L"devices.driver-unsigned", Cfg, L"Drivers Windows reports as unsigned", L"driver.signed, device.problem_code",
     L"signed = false = possible problem", L"Win32_PnPSignedDriver.IsSigned"},
    {L"devices.network-link", Cfg, L"Wired network link speed and duplex",
     L"net.wired, net.connected, net.link_speed_mbps, net.max_speed_mbps, net.duplex, net.speed_forced",
     L"Negotiated speed below the fastest speed the driver offers, or half duplex = possible",
     L"MSFT_NetAdapter link state; the driver's own *SpeedDuplex setting list (Microsoft standardized INF keywords)"},
    {L"devices.overall", Cfg, L"Devices without problems", L"devices.total, devices.problem_count, devices.signature_check",
     L"No device with a possible or confirmed problem code = ok; unreadable signatures = could not verify",
     L"CM_Get_DevNode_Status over every present device"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

bool inClass(const std::wstring& cls, std::initializer_list<const wchar_t*> names) {
    for (const wchar_t* n : names)
        if (equalsNoCase(cls, n)) return true;
    return false;
}

// Classes whose vendor drivers are worth keeping current. Display adapters are deliberately not
// here: the graphics checks own the graphics driver, and judging it twice would duplicate it.
bool isAgeJudgedClass(const std::wstring& cls) {
    return inClass(cls, {L"Net", L"HDC", L"SCSIAdapter", L"USB", L"System"});
}

std::wstring classNoun(const std::wstring& cls) {
    if (equalsNoCase(cls, L"Net")) return L"network";
    if (equalsNoCase(cls, L"USB")) return L"USB";
    if (equalsNoCase(cls, L"System")) return L"chipset/system";
    return L"storage controller";
}

std::wstring yearsText(double days) {
    const double years = std::floor(days / 365.25 * 10.0) / 10.0;
    return num(years) + L" years";
}

void problemCode(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto code = f.number(fact::kDeviceProblemCode);
    if (noteUnavailable(code, rule(L"devices.problem-code"), c, L"Device Manager status", out)) return;
    if (!code.present() || code.value <= 0) return;
    const auto number = static_cast<std::uint32_t>(code.value);
    const devices::ProblemInfo info = devices::describeProblem(number);
    const auto cls = f.text(fact::kDeviceClass);
    const auto bus = f.text(fact::kDeviceBus);

    FindingParts p;
    p.status = info.status;
    p.evidence = evidenceFrom({code.property, cls.property, bus.property});
    const std::wstring label = L"Code " + std::to_wstring(number);
    if (info.kind == devices::ProblemKind::NoDriver) {
        p.title = L"No driver is installed";
        p.explanation = info.explanation;
        if (cls.present() && !cls.value.empty()) p.explanation += L" The device class is \"" + cls.value + L"\".";
        p.explanation += L" Not every device without a driver is a problem: some are unused or optional.";
        p.recommendation = info.advice;
        out.push_back(makeFinding(rule(L"devices.no-driver"), c, std::move(p)));
        return;
    }
    p.title = info.name + L" (" + label + L")";
    p.explanation = info.explanation;
    p.recommendation = info.advice;
    if (number == 43 && bus.present() && equalsNoCase(bus.value, L"USB")) {
        p.explanation += L" For a USB device this often means Windows could not read its identification: a bad cable, a "
                         L"worn or underpowered port or hub, or a failing device.";
        p.recommendation = L"Try another cable and another port directly on the PC (not an unpowered hub); if it still "
                           L"fails on a second PC, the device is probably faulty.";
    }
    if (info.status == Status::Info) p.tags = TagSet{Tag::Misconfiguration};
    out.push_back(makeFinding(rule(L"devices.problem-code"), c, std::move(p)));
}

void driverAge(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto age = f.number(fact::kDriverAgeDays);
    const auto cls = f.text(fact::kDeviceClass);
    if (!age.present() || !cls.present() || !isAgeJudgedClass(cls.value)) return;
    if (age.value < threshold::kDriverAgeDaysPossible) return;
    FindingParts p;
    p.status = Status::Possible;
    p.tags = TagSet{Tag::Maintenance};
    p.evidence = evidenceFrom({age.property, cls.property});
    p.title = L"The " + classNoun(cls.value) + L" driver is " + yearsText(age.value) + L" old";
    p.explanation = L"Vendors release driver updates for stability, security and compatibility fixes. An old driver is "
                    L"not a fault by itself, and the vendor may simply have published nothing newer.";
    p.recommendation = L"Check the device or PC maker's support page for a newer driver, or Windows Update's optional "
                       L"updates.";
    out.push_back(makeFinding(rule(L"devices.driver-age"), c, std::move(p)));
}

void driverSigned(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto signedFact = f.flag(fact::kDriverSigned);
    if (!signedFact.present() || signedFact.value) return;
    // Code 52 is the same condition, already reported as a confirmed problem.
    if (const auto code = f.number(fact::kDeviceProblemCode); code.present() && code.value == 52) return;
    FindingParts p;
    p.status = Status::Possible;
    p.tags = TagSet{Tag::Security};
    p.evidence = evidenceFrom({signedFact.property});
    p.title = L"Windows reports this driver as not digitally signed";
    p.explanation = L"Signed drivers prove who published them and that they were not altered. Windows reports this one "
                    L"as unsigned; some old or virtual drivers are reported this way even though they are harmless.";
    p.recommendation = L"If you do not recognize the device, check where the driver came from; otherwise look for a "
                       L"signed version from the maker.";
    out.push_back(makeFinding(rule(L"devices.driver-unsigned"), c, std::move(p)));
}

std::wstring speedText(double mbps) {
    return mbps >= 1000 ? num(mbps / 1000.0) + L" Gbps" : num(mbps) + L" Mbps";
}

void networkLink(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto wired = f.flag(fact::kNetWired);
    const auto connected = f.flag(fact::kNetConnected);
    if (!wired.present() || !wired.value || !connected.present() || !connected.value) return;
    const auto link = f.number(fact::kNetLinkSpeedMbps);
    const auto maxSpeed = f.number(fact::kNetMaxSpeedMbps);
    const auto duplex = f.text(fact::kNetDuplex);
    const auto forced = f.flag(fact::kNetSpeedForced);
    const RuleInfo& r = rule(L"devices.network-link");
    if (noteUnavailable(link, r, c, L"Network link speed", out)) return;
    if (noteUnavailable(maxSpeed, r, c, L"Network adapter's top speed", out)) return;
    if (!link.present() || !maxSpeed.present()) return;

    FindingParts p;
    p.tags = TagSet{Tag::Bottleneck};
    p.evidence = evidenceFrom({link.property, maxSpeed.property, duplex.property, forced.property});
    const bool slow = link.value > 0 && link.value < maxSpeed.value;
    const bool half = duplex.present() && duplex.value == L"Half";
    if (slow || half) {
        p.status = Status::Possible;
        if (slow) {
            p.title = L"The network link runs at " + speedText(link.value) + L", the adapter can do " + speedText(maxSpeed.value);
            if (forced.present() && forced.value) {
                p.explanation = L"The adapter's speed setting is fixed instead of automatic, which keeps it below its top speed.";
                p.recommendation = L"Set the adapter's Speed & Duplex to Auto Negotiation (Device Manager > adapter > "
                                   L"Properties > Advanced).";
            } else {
                p.explanation = L"The two ends agreed on a lower speed than the adapter supports. The usual causes are a "
                                L"damaged or old cable, a dirty or worn port, or a router or switch port that only "
                                L"supports the lower speed.";
                p.recommendation = L"Try another network cable (Cat 5e or better) and another port on the router or switch.";
            }
        } else {
            p.title = L"The network link is running at half duplex";
            p.explanation = L"Modern links run at full duplex. Half duplex usually means a faulty cable, or one side set to a "
                            L"fixed speed while the other negotiates automatically.";
            p.recommendation = L"Set both sides to automatic negotiation, or try another cable and port.";
        }
        if (slow && half) p.title += L" (half duplex)";
    } else {
        p.status = Status::Ok;
        p.title = L"The network link runs at " + speedText(link.value) + L", the adapter's top speed";
        p.explanation = L"The adapter negotiated the fastest speed its driver offers.";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void overall(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto total = f.number(fact::kDevicesTotal);
    const auto problems = f.number(fact::kDevicesProblemCount);
    const auto signature = f.text(fact::kDevicesSignatureCheck);
    const RuleInfo& r = rule(L"devices.overall");
    noteUnavailable(signature, r, c, L"Driver signatures", out);
    if (!total.present() || !problems.present() || problems.value > 0) return;
    FindingParts p;
    p.status = Status::Ok;
    p.evidence = evidenceFrom({total.property, problems.property});
    p.title = L"No device reports a problem (" + num(total.value) + L" devices checked)";
    p.explanation = L"Device Manager shows no error code for any present device, apart from devices that were turned "
                    L"off on purpose.";
    out.push_back(makeFinding(r, c, std::move(p)));
}

}  // namespace

std::span<const RuleInfo> deviceRules() { return kRules; }

void evaluateDevices(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        const Facts f(c);
        problemCode(c, f, out);
        driverAge(c, f, out);
        driverSigned(c, f, out);
        networkLink(c, f, out);
        overall(c, f, out);
    }
}

}  // namespace pchc::rules
