#include "ui/devices_list.h"

#include <commctrl.h>

#include "core/devices/devices_view.h"
#include "ui/list_view.h"
#include "ui/status_icons.h"

namespace pchc::ui {

const wchar_t* devicesDetailsHint() { return devices::devicesDetailsHint(); }

HWND createDevicesList(HWND parent, int id, int dpi) {
    return createReportList(parent, id,
                            {{L"Device", 250}, {L"Class", 130}, {L"Status", 230}, {L"Driver", 170}, {L"Driver date", 80}}, dpi);
}

void populateDevicesList(HWND list, const Report& report) {
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    for (const devices::DeviceRow& r : devices::deviceRows(report)) {
        if (r.header) {
            addRow(list, {r.name, L"", L"", L"", L""}, I_IMAGENONE, kDevicesGroupHeader);
            continue;
        }
        addRow(list, {r.name, devices::classTitle(r.deviceClass), r.state, r.driver, r.date}, statusIcon(r.status),
               r.component ? static_cast<LPARAM>(*r.component) : -1);
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
}

std::wstring describeDevicesRow(const Report& report, LPARAM param) {
    if (param < 0 || static_cast<std::size_t>(param) >= report.components.size()) return devicesDetailsHint();
    return devices::describeDevice(report.components[static_cast<std::size_t>(param)]);
}

}  // namespace pchc::ui
