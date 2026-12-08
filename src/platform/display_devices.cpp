#include "platform/display_devices.h"

#include <windows.h>

#include <devpropdef.h>
#include <setupapi.h>

#include <cstring>

#include "platform/win_error.h"

namespace pchc::platform {
namespace {

// Values from devpkey.h / pciprop.h / devguid.h, spelled out so no INITGUID is needed.
constexpr GUID kDisplayClass{0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};
constexpr GUID kDeviceKeys{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}};
constexpr GUID kDriverKeys{0xa8b865dd, 0x2e3d, 0x4094, {0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd6}};
constexpr GUID kPciKeys{0x3ab22e31, 0x8264, 0x4b4e, {0x9a, 0xf5, 0xa8, 0xd2, 0xd8, 0xe3, 0x3e, 0x62}};
constexpr DEVPROPKEY kDeviceDesc{kDeviceKeys, 2}, kHardwareIds{kDeviceKeys, 3}, kBusNumber{kDeviceKeys, 23};
constexpr DEVPROPKEY kDriverDate{kDriverKeys, 2}, kDriverVersion{kDriverKeys, 3}, kDriverProvider{kDriverKeys, 9};
constexpr DEVPROPKEY kCurrentLinkSpeed{kPciKeys, 9}, kCurrentLinkWidth{kPciKeys, 10}, kMaxLinkSpeed{kPciKeys, 11},
    kMaxLinkWidth{kPciKeys, 12};

struct Raw {
    DEVPROPTYPE type = 0;
    std::vector<std::uint8_t> data;
};

// nullopt = the device does not have this property; failure = the query itself failed.
std::optional<Result<Raw>> property(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    Raw raw;
    DWORD size = 0;
    if (!SetupDiGetDevicePropertyW(set, &dev, &key, &raw.type, nullptr, 0, &size, 0)) {
        const DWORD err = GetLastError();
        if (err == ERROR_NOT_FOUND) return std::nullopt;
        if (err != ERROR_INSUFFICIENT_BUFFER) return Result<Raw>::fail(win32ErrorMessage(err));
    }
    raw.data.resize(size);
    if (!SetupDiGetDevicePropertyW(set, &dev, &key, &raw.type, raw.data.data(), size, &size, 0))
        return Result<Raw>::fail(win32ErrorMessage(GetLastError()));
    raw.data.resize(size);
    return Result<Raw>(std::move(raw));
}

std::wstring asString(const Raw& r) {
    std::wstring s(r.data.size() / sizeof(wchar_t), L'\0');
    if (!s.empty()) std::memcpy(s.data(), r.data.data(), s.size() * sizeof(wchar_t));
    s.resize(std::wcslen(s.c_str()));  // stops at the first NUL: first entry of a string list
    return s;
}

std::optional<Result<std::wstring>> stringProp(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    auto p = property(set, dev, key);
    if (!p) return std::nullopt;
    if (!*p) return Result<std::wstring>::fail(p->error());
    if ((*p)->type != DEVPROP_TYPE_STRING && (*p)->type != DEVPROP_TYPE_STRING_LIST)
        return Result<std::wstring>::fail(L"Unexpected property type");
    return Result<std::wstring>(asString(**p));
}

std::optional<Result<std::uint32_t>> uintProp(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    auto p = property(set, dev, key);
    if (!p) return std::nullopt;
    if (!*p) return Result<std::uint32_t>::fail(p->error());
    if ((*p)->type != DEVPROP_TYPE_UINT32 || (*p)->data.size() != 4)
        return Result<std::uint32_t>::fail(L"Unexpected property type");
    std::uint32_t v = 0;
    std::memcpy(&v, (*p)->data.data(), 4);
    return Result<std::uint32_t>(v);
}

std::optional<Result<std::int64_t>> dateProp(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    auto p = property(set, dev, key);
    if (!p) return std::nullopt;
    if (!*p) return Result<std::int64_t>::fail(p->error());
    if ((*p)->type != DEVPROP_TYPE_FILETIME || (*p)->data.size() != 8)
        return Result<std::int64_t>::fail(L"Unexpected property type");
    std::uint64_t ticks = 0;
    std::memcpy(&ticks, (*p)->data.data(), 8);
    constexpr std::uint64_t kUnixEpochTicks = 116444736000000000ull;
    if (ticks < kUnixEpochTicks) return Result<std::int64_t>::fail(L"Driver date is before 1970");
    return Result<std::int64_t>(static_cast<std::int64_t>((ticks - kUnixEpochTicks) / 10000));
}

template <class T>
std::optional<T> plain(std::optional<Result<T>> r) {
    if (r && *r) return **r;
    return std::nullopt;
}

}  // namespace

Result<std::vector<gpu::DisplayDevice>> listDisplayDevices() {
    using Result_t = Result<std::vector<gpu::DisplayDevice>>;
    HDEVINFO set = SetupDiGetClassDevsW(&kDisplayClass, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return Result_t::fail(L"Display devices could not be listed: " + win32ErrorMessage(GetLastError()));
    std::vector<gpu::DisplayDevice> out;
    for (DWORD i = 0;; ++i) {
        SP_DEVINFO_DATA dev{};
        dev.cbSize = sizeof dev;
        if (!SetupDiEnumDeviceInfo(set, i, &dev)) break;
        gpu::DisplayDevice d;
        d.description = plain(stringProp(set, dev, kDeviceDesc)).value_or(L"");
        d.hardwareId = plain(stringProp(set, dev, kHardwareIds)).value_or(L"");
        d.busNumber = plain(uintProp(set, dev, kBusNumber));
        d.driverVersion = stringProp(set, dev, kDriverVersion);
        d.driverDateUnixMs = dateProp(set, dev, kDriverDate);
        d.driverProvider = plain(stringProp(set, dev, kDriverProvider));
        d.linkWidth = uintProp(set, dev, kCurrentLinkWidth);
        d.maxLinkWidth = uintProp(set, dev, kMaxLinkWidth);
        d.linkSpeed = uintProp(set, dev, kCurrentLinkSpeed);
        d.maxLinkSpeed = uintProp(set, dev, kMaxLinkSpeed);
        out.push_back(std::move(d));
    }
    SetupDiDestroyDeviceInfoList(set);
    return out;
}

}  // namespace pchc::platform
