// Uptime and lifetime facts: the "Lifetime" components and findings, built from raw readings so
// the logic is testable without Windows. Sources and limits are documented in docs/LIFETIME.md.
//
// Real counters (drive power-on hours and the like) stay with the components that read them;
// this module adds what only Windows records: uptime, the event-log power history, device
// install dates and the monitor's EDID date, plus a clearly labeled GPU on-time *estimate*.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/lifetime/power_history.h"
#include "core/model.h"
#include "core/result.h"

namespace pchc::lifetime {

inline constexpr std::wstring_view kLifetimeIdPrefix = L"lifetime/";
inline bool isLifetimeComponent(std::wstring_view id) { return id.starts_with(kLifetimeIdPrefix); }

inline constexpr wchar_t kUptimeId[] = L"lifetime/uptime";
inline constexpr wchar_t kHistoryId[] = L"lifetime/history";
inline constexpr wchar_t kGpuIdPrefix[] = L"lifetime/gpu/";
inline constexpr wchar_t kMonitorIdPrefix[] = L"lifetime/monitor/";

// A device's install dates from its device properties (DEVPKEY_Device_FirstInstallDate /
// DEVPKEY_Device_LastArrivalDate).
struct DeviceDates {
    std::wstring description;
    Result<std::int64_t> firstInstallUnixMs;
    Result<std::int64_t> lastArrivalUnixMs;
    std::wstring bus;  // Device enumerator from the instance ID: "PCI" for a card or integrated GPU, "ROOT" for a software driver; empty if unknown.
};

struct MonitorReading {
    std::wstring description;              // Device description ("Generic PnP Monitor"); empty if none.
    Result<std::vector<std::uint8_t>> edid;
    Result<std::int64_t> firstInstallUnixMs;
};

struct LifetimeInputs {
    std::int64_t nowUnixMs = 0;
    Result<std::int64_t> uptimeMs;         // GetTickCount64
    Result<std::int64_t> awakeSinceStartMs;  // QueryUnbiasedInterruptTime (sleep and hibernation excluded)
    Result<bool> fastStartup;              // HiberbootEnabled
    Result<PowerHistory> history;
    Result<std::vector<DeviceDates>> gpus;
    Result<std::vector<MonitorReading>> monitors;
};

struct LifetimeOutput {
    std::vector<Component> components;
    std::vector<Finding> findings;
};

LifetimeOutput buildLifetime(const LifetimeInputs& in);

// True for display-class entries that are not hardware (Basic Display, Remote Display, Hyper-V).
bool isSoftwareDisplayDevice(std::wstring_view description);

// Hours with one decimal, for numeric "h" properties.
double hoursOf(std::int64_t ms);

// Display label for a lifetime key ("lifetime.awake_h" -> "Awake time (at least)"); unknown keys unchanged.
std::wstring_view propertyLabel(std::wstring_view key);

}  // namespace pchc::lifetime
