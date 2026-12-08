#include "platform/lifetime.h"

#include <windows.h>

#include <setupapi.h>

#include <iterator>
#include <string_view>

#include "platform/device_props.h"
#include "platform/registry.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

// GUID_DEVCLASS_DISPLAY and GUID_DEVCLASS_MONITOR (devguid.h).
constexpr GUID kDisplayClass{0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
constexpr GUID kMonitorClass{0x4d36e96e, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

Result<std::int64_t> dateProperty(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key, const wchar_t* what) {
    auto r = devprop::fileTimeUnixMs(set, dev, key);
    if (!r) return Result<std::int64_t>::fail(std::wstring(L"Windows did not record the ") + what + L" for this device");
    return std::move(*r);
}

// The monitor's EDID as Windows stored it from the display: Device Parameters\EDID.
Result<std::vector<std::uint8_t>> readEdid(HDEVINFO set, SP_DEVINFO_DATA& dev) {
    HKEY key = SetupDiOpenDevRegKey(set, &dev, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ);
    if (key == INVALID_HANDLE_VALUE)
        return Result<std::vector<std::uint8_t>>::fail(L"The monitor's device key could not be opened: " +
                                                       win32ErrorMessage(GetLastError()));
    std::vector<std::uint8_t> data(512);
    DWORD size = static_cast<DWORD>(data.size()), type = 0;
    const LSTATUS st = RegQueryValueExW(key, L"EDID", nullptr, &type, data.data(), &size);
    RegCloseKey(key);
    if (st == ERROR_FILE_NOT_FOUND) return Result<std::vector<std::uint8_t>>::fail(L"The monitor reported no EDID to Windows");
    if (st != ERROR_SUCCESS)
        return Result<std::vector<std::uint8_t>>::fail(L"The EDID could not be read: " + win32ErrorMessage(static_cast<DWORD>(st)));
    if (type != REG_BINARY) return Result<std::vector<std::uint8_t>>::fail(L"The EDID value is not binary data");
    data.resize(size);
    return data;
}

template <class Fn>
bool forEachPresent(const GUID& cls, Fn&& fn, std::wstring& error) {
    HDEVINFO set = SetupDiGetClassDevsW(&cls, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) {
        error = win32ErrorMessage(GetLastError());
        return false;
    }
    for (DWORD i = 0;; ++i) {
        SP_DEVINFO_DATA dev{};
        dev.cbSize = sizeof dev;
        if (!SetupDiEnumDeviceInfo(set, i, &dev)) break;
        fn(set, dev);
    }
    SetupDiDestroyDeviceInfoList(set);
    return true;
}

std::wstring description(HDEVINFO set, SP_DEVINFO_DATA& dev) {
    using namespace devprop;
    if (auto name = plain(string(set, dev, kFriendlyName))) return *name;
    return plain(string(set, dev, kDeviceDesc)).value_or(L"");  // The report names it by position.
}

// "PCI" from "PCI\\VEN_10DE&DEV_2803&SUBSYS_...\\4&...": the bus the device is enumerated on.
std::wstring enumeratorOf(HDEVINFO set, SP_DEVINFO_DATA& dev) {
    wchar_t id[512]{};  // Instance IDs are at most 200 characters (MAX_DEVICE_ID_LEN).
    if (!SetupDiGetDeviceInstanceIdW(set, &dev, id, static_cast<DWORD>(std::size(id)), nullptr)) return {};
    std::wstring_view v(id);
    return std::wstring(v.substr(0, v.find(L'\\')));
}

}  // namespace

std::int64_t tickUptimeMs() { return static_cast<std::int64_t>(GetTickCount64()); }

Result<std::int64_t> unbiasedAwakeMs() {
    ULONGLONG t = 0;  // 100 ns units, sleep and hibernation excluded.
    if (!QueryUnbiasedInterruptTime(&t)) return Result<std::int64_t>::fail(win32ErrorMessage(GetLastError()));
    return static_cast<std::int64_t>(t / 10'000);
}

Result<bool> fastStartupEnabled() {
    const auto v = readRegistryInteger(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Power",
                                       L"HiberbootEnabled");
    if (!v) return Result<bool>::fail(L"HiberbootEnabled: " + v.error());
    return *v != 0;
}

Result<std::vector<lifetime::DeviceDates>> displayAdapterDates() {
    std::vector<lifetime::DeviceDates> out;
    std::wstring error;
    const bool ok = forEachPresent(kDisplayClass, [&](HDEVINFO set, SP_DEVINFO_DATA& dev) {
        lifetime::DeviceDates d;
        d.description = description(set, dev);
        d.bus = enumeratorOf(set, dev);
        d.firstInstallUnixMs = dateProperty(set, dev, devprop::kFirstInstallDate, L"first install date");
        d.lastArrivalUnixMs = dateProperty(set, dev, devprop::kLastArrivalDate, L"last arrival date");
        out.push_back(std::move(d));
    }, error);
    if (!ok) return Result<std::vector<lifetime::DeviceDates>>::fail(L"Display adapters could not be listed: " + error);
    return out;
}

Result<std::vector<lifetime::MonitorReading>> monitorReadings() {
    std::vector<lifetime::MonitorReading> out;
    std::wstring error;
    const bool ok = forEachPresent(kMonitorClass, [&](HDEVINFO set, SP_DEVINFO_DATA& dev) {
        lifetime::MonitorReading m;
        m.description = description(set, dev);
        m.edid = readEdid(set, dev);
        m.firstInstallUnixMs = dateProperty(set, dev, devprop::kFirstInstallDate, L"first install date");
        out.push_back(std::move(m));
    }, error);
    if (!ok) return Result<std::vector<lifetime::MonitorReading>>::fail(L"Monitors could not be listed: " + error);
    return out;
}

}  // namespace pchc::platform
