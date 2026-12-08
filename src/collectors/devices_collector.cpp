#include "collectors/devices_collector.h"

#include "core/devices/device_info.h"
#include "core/devices/problem_codes.h"
#include "platform/com.h"
#include "platform/devices.h"
#include "platform/sysinfo.h"

namespace pchc {
namespace {

std::wstring lowerKey(std::wstring s) {
    for (wchar_t& c : s)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
    return s;
}

}  // namespace

const CollectorInfo& DevicesCollector::info() const noexcept {
    // Everything here is readable by a standard user: SetupAPI, WMI and the driver's settings
    // under HKLM (read only). The WMI signature query is the slow part.
    static const CollectorInfo kInfo{L"devices.drivers", L"Devices and drivers", Category::Configuration, Access::User,
                                     Intensity::Passive, 4};
    return kInfo;
}

void DevicesCollector::collect(const CollectContext& ctx, CollectorOutput& out) {
    platform::ComApartment com;
    ctx.step(L"Listing devices", 0.0);
    auto present = platform::enumeratePresentDevices();
    if (!present) {
        out.outcome = RunOutcome::Failed;
        out.message = present.error();
        return;
    }
    if (ctx.cancelled()) return;

    ctx.step(L"Reading driver signatures", 0.3);
    std::wstring signatureError;
    std::unordered_map<std::wstring, devices::DriverSignature> signatures;
    if (!com.ok()) {
        signatureError = L"COM could not be initialized";
    } else if (auto s = platform::readDriverSignatures()) {
        signatures = std::move(*s);
    } else {
        signatureError = s.error();
    }
    if (ctx.cancelled()) return;

    ctx.step(L"Reading network links", 0.7);
    std::wstring networkError;
    std::unordered_map<std::wstring, devices::NetworkSnapshot> links;
    bool anyNetworkClass = false;
    for (const platform::PresentDevice& d : *present) anyNetworkClass = anyNetworkClass || d.snapshot.className == L"Net";
    if (anyNetworkClass) {
        if (!com.ok()) {
            networkError = L"COM could not be initialized";
        } else if (auto n = platform::readNetworkLinks()) {
            links = std::move(*n);
        } else {
            networkError = n.error();
        }
    }
    if (ctx.cancelled()) return;

    ctx.step(L"Building the device list", 0.9);
    const std::int64_t now = platform::nowUnixMs();
    devices::DeviceCounts counts;
    for (platform::PresentDevice& d : *present) {
        devices::DeviceSnapshot& s = d.snapshot;
        const std::wstring key = lowerKey(s.instanceId);
        if (signatureError.empty())
            if (const auto it = signatures.find(key); it != signatures.end()) s.signature = it->second;
        if (s.className == L"Net")
            if (const auto it = links.find(key); it != links.end()) {
                s.network = it->second;
                if (s.network->wired && s.network->connected) {
                    const platform::SpeedSetting setting = platform::readSpeedSetting(d.driverKey);
                    s.network->maxSpeedMbps = setting.maxSpeedMbps;
                    s.network->speedForced = setting.forced;
                }
            }
        ++counts.total;
        if (s.problemCode) {
            const Status verdict = devices::describeProblem(*s.problemCode).status;
            if (verdict == Status::Possible || verdict == Status::Confirmed) ++counts.problems;
        }
        out.components.push_back(devices::deviceComponent(s, now));
    }
    out.components.push_back(devices::summaryComponent(counts, signatureError));

    std::wstring why;
    if (!signatureError.empty()) why = L"Driver signatures could not be read: " + signatureError;
    if (!networkError.empty()) why += (why.empty() ? L"" : L" ") + std::wstring(L"Network link state could not be read: ") + networkError;
    if (!why.empty()) {
        out.outcome = RunOutcome::Partial;
        out.message = why;
    }
    ctx.step(L"Done", 1.0);
}

}  // namespace pchc
