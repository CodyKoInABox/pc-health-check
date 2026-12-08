#include "core/devices/devices_view.h"

#include <algorithm>
#include <cwctype>
#include <map>

#include "core/devices/problem_codes.h"
#include "core/rules/devices.h"
#include "core/text.h"

namespace pchc::devices {
namespace {

constexpr const wchar_t kHint[] = L"Select a device to see its status, driver and what Windows reports about it.";

struct ClassName {
    const wchar_t* cls;
    const wchar_t* title;
};

constexpr ClassName kClassTitles[] = {
    {L"Net", L"Network adapters"},
    {L"Display", L"Display adapters"},
    {L"USB", L"USB controllers and hubs"},
    {L"HDC", L"IDE/SATA controllers"},
    {L"SCSIAdapter", L"Storage controllers"},
    {L"DiskDrive", L"Disk drives"},
    {L"CDROM", L"DVD/CD-ROM drives"},
    {L"System", L"System devices"},
    {L"HIDClass", L"Human interface devices"},
    {L"Keyboard", L"Keyboards"},
    {L"Mouse", L"Mice and pointing devices"},
    {L"Monitor", L"Monitors"},
    {L"MEDIA", L"Sound, video and game controllers"},
    {L"AudioEndpoint", L"Audio inputs and outputs"},
    {L"Bluetooth", L"Bluetooth"},
    {L"Processor", L"Processors"},
    {L"Battery", L"Batteries"},
    {L"Camera", L"Cameras"},
    {L"Image", L"Imaging devices"},
    {L"Ports", L"Ports (COM and LPT)"},
    {L"WPD", L"Portable devices"},
    {L"Volume", L"Storage volumes"},
    {L"SoftwareComponent", L"Software components"},
    {L"SoftwareDevice", L"Software devices"},
    {L"Firmware", L"Firmware"},
    {L"Computer", L"Computer"},
    {L"Printer", L"Printers"},
    {L"PrintQueue", L"Print queues"},
    {L"SmartCardReader", L"Smart card readers"},
};

std::wstring textOf(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) {
            if (const auto* s = std::get_if<std::wstring>(&p.value)) return *s;
            return {};
        }
    return {};
}

bool lessNoCase(const std::wstring& a, const std::wstring& b) {
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                        [](wchar_t x, wchar_t y) { return std::towlower(x) < std::towlower(y); });
}

std::vector<Finding> findingsOf(const Component& c) {
    Report one;
    one.components.push_back(c);
    std::vector<Finding> out;
    rules::evaluateDevices(one, out);
    return out;
}

std::wstring statusWord(Status s) {
    switch (s) {
        case Status::Confirmed: return L"Problem";
        case Status::Possible: return L"Possible problem";
        case Status::Unavailable: return L"Could not verify";
        case Status::Info: return L"Note";
        case Status::Ok: return L"OK";
    }
    return L"";
}

struct Summary {
    Status status = Status::Ok;
    std::wstring state = L"OK";
};

Summary worstFinding(const std::vector<Finding>& findings) {
    const Finding* worst = nullptr;
    for (const Finding& f : findings)
        if (f.status != Status::Ok && (!worst || severityRank(f.status) > severityRank(worst->status))) worst = &f;
    Summary s;
    if (worst) {
        s.status = worst->status;
        s.state = worst->title;
    }
    return s;
}

bool needsAttention(Status s) { return s == Status::Possible || s == Status::Confirmed; }

std::wstring driverText(const Component& c) {
    const std::wstring provider = textOf(c, L"driver.provider");
    const std::wstring version = textOf(c, L"driver.version");
    if (provider.empty() && version.empty()) return {};
    return provider.empty() ? version : version.empty() ? provider : provider + L" " + version;
}

std::wstring labelOf(std::wstring_view key) {
    struct L {
        std::wstring_view key;
        const wchar_t* label;
    };
    static constexpr L kLabels[] = {
        {L"device.class", L"Class"},          {L"device.manufacturer", L"Maker"},     {L"device.bus", L"Connected through"},
        {L"device.hardware_id", L"Hardware ID"}, {L"device.problem_code", L"Problem code"}, {L"device.problem", L"Problem"},
        {L"driver.provider", L"Driver provider"}, {L"driver.version", L"Driver version"}, {L"driver.date", L"Driver date"},
        {L"driver.inf", L"Driver INF"},       {L"driver.age_days", L"Driver age"},    {L"driver.signed", L"Driver signed"},
        {L"driver.signer", L"Signed by"},     {L"net.wired", L"Wired (Ethernet)"},    {L"net.connected", L"Link up"},
        {L"net.link_speed_mbps", L"Link speed"}, {L"net.max_speed_mbps", L"Fastest speed the driver offers"},
        {L"net.duplex", L"Duplex"},           {L"net.speed_forced", L"Speed setting is fixed"},
    };
    for (const L& l : kLabels)
        if (l.key == key) return l.label;
    return std::wstring(key);
}

}  // namespace

bool isDeviceComponent(const Component& c) {
    return c.id.rfind(L"devices/", 0) == 0 && c.id != L"devices/summary";
}

bool isDevicesTabComponent(const Component& c) { return c.id.rfind(L"devices/", 0) == 0; }

std::wstring summaryText(const Report& report) {
    for (const Component& c : report.components) {
        if (c.id != L"devices/summary") continue;
        const auto number = [&](std::wstring_view key) -> std::optional<std::int64_t> {
            for (const Property& p : c.properties)
                if (p.key == key)
                    if (const auto* n = std::get_if<std::int64_t>(&p.value)) return *n;
            return std::nullopt;
        };
        std::wstring t;
        const auto total = number(L"devices.total"), problems = number(L"devices.problem_count");
        if (total) t = std::to_wstring(*total) + (*total == 1 ? L" device checked" : L" devices checked");
        if (total && problems)
            t += L", " + (*problems == 0 ? std::wstring(L"none") : std::to_wstring(*problems)) + L" with problems";
        if (!t.empty()) t += L".";
        for (const Property& p : c.properties)
            if (p.key == L"devices.signature_check") {
                if (const auto* u = std::get_if<Unavailable>(&p.value))
                    t += (t.empty() ? L"" : L" ") + std::wstring(L"Driver signatures could not be read: ") + u->reason;
                else if (const auto* s = std::get_if<std::wstring>(&p.value))
                    t += (t.empty() ? L"" : L" ") + *s + L".";
            }
        return t;
    }
    return {};
}

std::wstring classTitle(const std::wstring& className) {
    if (className.empty()) return L"Other devices";
    for (const ClassName& c : kClassTitles)
        if (equalsNoCase(className, c.cls)) return c.title;
    return className;
}

const wchar_t* devicesDetailsHint() { return kHint; }

std::vector<DeviceRow> deviceRows(const Report& report) {
    struct Entry {
        DeviceRow row;
        std::wstring groupTitle;
    };
    std::vector<Entry> attention, others;
    for (std::size_t i = 0; i < report.components.size(); ++i) {
        const Component& c = report.components[i];
        if (!isDeviceComponent(c)) continue;
        const Summary s = worstFinding(findingsOf(c));
        DeviceRow r;
        r.name = c.name;
        r.deviceClass = textOf(c, L"device.class");
        r.state = s.state;
        r.status = s.status;
        r.driver = driverText(c);
        r.date = textOf(c, L"driver.date");
        r.component = i;
        const std::wstring title = classTitle(r.deviceClass);
        (needsAttention(s.status) ? attention : others).push_back({std::move(r), title});
    }
    const auto byName = [](const Entry& a, const Entry& b) { return lessNoCase(a.row.name, b.row.name); };
    std::stable_sort(attention.begin(), attention.end(), [&](const Entry& a, const Entry& b) {
        if (a.row.status != b.row.status) return severityRank(a.row.status) > severityRank(b.row.status);
        return byName(a, b);
    });
    std::vector<DeviceRow> out;
    const auto header = [](const std::wstring& title, std::size_t count) {
        DeviceRow h;
        h.header = true;
        h.name = title + L" (" + std::to_wstring(count) + L")";
        return h;
    };
    if (!attention.empty()) {
        out.push_back(header(L"Devices that need attention", attention.size()));
        for (Entry& e : attention) out.push_back(std::move(e.row));
    }
    std::map<std::wstring, std::vector<Entry*>, bool (*)(const std::wstring&, const std::wstring&)> groups(lessNoCase);
    for (Entry& e : others) groups[e.groupTitle].push_back(&e);
    for (auto& [title, entries] : groups) {
        std::stable_sort(entries.begin(), entries.end(), [&](const Entry* a, const Entry* b) { return byName(*a, *b); });
        out.push_back(header(title, entries.size()));
        for (Entry* e : entries) out.push_back(std::move(e->row));
    }
    return out;
}

std::wstring describeDevice(const Component& c) {
    std::wstring t = c.name + L"\r\n";
    const std::vector<Finding> findings = findingsOf(c);
    const Summary s = worstFinding(findings);
    if (s.status == Status::Ok) t += L"OK: Windows reports no problem with this device.\r\n";
    for (const Finding& f : findings) {
        if (f.status == Status::Ok) continue;
        t += L"\r\n" + statusWord(f.status) + L": " + f.title + L"\r\n";
        if (!f.explanation.empty()) t += f.explanation + L"\r\n";
        if (!f.recommendation.empty()) t += L"What you can do: " + f.recommendation + L"\r\n";
    }
    t += L"\r\nWhat Windows reports\r\n";
    for (const Property& p : c.properties) {
        std::wstring value = formatValue(p.value);
        if (const auto* u = std::get_if<Unavailable>(&p.value); u && !u->reason.empty()) value += L" (" + u->reason + L")";
        else if (!p.unit.empty()) value += L" " + p.unit;
        t += L"  " + labelOf(p.key) + L": " + value + L"   [" + p.source + L"]\r\n";
    }
    return t;
}

}  // namespace pchc::devices
