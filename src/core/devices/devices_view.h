// Rows and details text for the Devices tab: one dense list grouped by device class, with the
// devices that need attention in a group of their own at the top. Pure; the UI only draws it.
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/model.h"

namespace pchc::devices {

struct DeviceRow {
    bool header = false;  // A group title row ("Network adapters (3)").
    std::wstring name;    // Device name, or the group title for a header.
    std::wstring deviceClass;
    std::wstring state;   // "OK", "Disabled", or the worst finding's title.
    std::wstring driver;  // "Realtek 10.68.1004.2023"
    std::wstring date;    // Driver date, "2023-05-14", or empty.
    Status status = Status::Ok;
    std::optional<std::size_t> component;  // Index into Report::components; none for headers.
};

// Friendly group title for a setup class name ("Net" -> "Network adapters"); unknown classes
// keep their own name, and an empty class is "Other devices".
std::wstring classTitle(const std::wstring& className);

// First group: devices with a possible or confirmed finding, worst first. Then one group per
// class (alphabetical by title), devices alphabetical. Components that are not devices (and
// the roll-up) are skipped; with no devices the result is empty.
std::vector<DeviceRow> deviceRows(const Report& report);

// True for "devices/<hash>" components, false for the roll-up and anything else.
bool isDeviceComponent(const Component& c);

// Details pane text: the device's findings in plain language, then its facts with sources.
std::wstring describeDevice(const Component& c);

const wchar_t* devicesDetailsHint();

}  // namespace pchc::devices
