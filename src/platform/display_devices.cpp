#include "platform/display_devices.h"

#include <windows.h>

#include "platform/device_props.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

// GUID_DEVCLASS_DISPLAY (devguid.h).
constexpr GUID kDisplayClass{0x4d36e968, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

}  // namespace

Result<std::vector<gpu::DisplayDevice>> listDisplayDevices() {
    using Result_t = Result<std::vector<gpu::DisplayDevice>>;
    HDEVINFO set = SetupDiGetClassDevsW(&kDisplayClass, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE)
        return Result_t::fail(L"Display devices could not be listed: " + win32ErrorMessage(GetLastError()));
    using namespace devprop;
    std::vector<gpu::DisplayDevice> out;
    for (DWORD i = 0;; ++i) {
        SP_DEVINFO_DATA dev{};
        dev.cbSize = sizeof dev;
        if (!SetupDiEnumDeviceInfo(set, i, &dev)) break;
        gpu::DisplayDevice d;
        d.description = plain(string(set, dev, kDeviceDesc)).value_or(L"");
        d.hardwareId = plain(string(set, dev, kHardwareIds)).value_or(L"");
        d.busNumber = plain(uint32(set, dev, kBusNumber));
        d.driverVersion = string(set, dev, kDriverVersion);
        d.driverDateUnixMs = fileTimeUnixMs(set, dev, kDriverDate);
        d.driverProvider = plain(string(set, dev, kDriverProvider));
        d.linkWidth = uint32(set, dev, kCurrentLinkWidth);
        d.maxLinkWidth = uint32(set, dev, kMaxLinkWidth);
        d.linkSpeed = uint32(set, dev, kCurrentLinkSpeed);
        d.maxLinkSpeed = uint32(set, dev, kMaxLinkSpeed);
        out.push_back(std::move(d));
    }
    SetupDiDestroyDeviceInfoList(set);
    return out;
}

}  // namespace pchc::platform
