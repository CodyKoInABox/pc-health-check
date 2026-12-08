#include "platform/power.h"

#include <windows.h>

#include <powrprof.h>
#include <setupapi.h>
#include <winioctl.h>

#include <cstddef>
#include <cstring>
#include <memory>
#include <span>

#include "core/power/battery_data.h"
#include "platform/dll.h"
#include "platform/handle.h"
#include "platform/registry.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

using power::BatteryReading;

// The battery class driver's interface (batclass.h in the Driver Kit; not in every SDK, so the codes
// are spelled out from the documentation). Only these three read-only queries can be expressed: there
// is deliberately no way to send IOCTL_BATTERY_SET_INFORMATION, which can change alarm settings.
constexpr DWORD kFileDeviceBattery = 0x00000029;
enum class BatteryIoctl : DWORD {
    QueryTag = CTL_CODE(kFileDeviceBattery, 0x10, METHOD_BUFFERED, FILE_READ_ACCESS),
    QueryInformation = CTL_CODE(kFileDeviceBattery, 0x11, METHOD_BUFFERED, FILE_READ_ACCESS),
    QueryStatus = CTL_CODE(kFileDeviceBattery, 0x13, METHOD_BUFFERED, FILE_READ_ACCESS),
};

// BATTERY_QUERY_INFORMATION_LEVEL values.
enum BatteryInfoLevel : ULONG {
    kInformation = 0,
    kManufactureDate = 5,
    kDeviceName = 4,
    kManufactureName = 6,
    kSerialNumber = 8,
};

struct QueryInformationInput {  // BATTERY_QUERY_INFORMATION
    ULONG batteryTag;
    ULONG informationLevel;
    LONG atRate;
};
struct WaitStatusInput {  // BATTERY_WAIT_STATUS: a zero timeout returns the current status at once.
    ULONG batteryTag;
    ULONG timeout;
    ULONG powerState;
    ULONG lowCapacity;
    ULONG highCapacity;
};

// GUID_DEVICE_BATTERY, the interface class of battery devices.
constexpr GUID kBatteryInterface = {0x72631e54, 0x78a4, 0x11d0, {0xbc, 0xf7, 0x00, 0xaa, 0x00, 0xb7, 0xb3, 0x2a}};

struct DevInfoDeleter {
    void operator()(void* h) const { SetupDiDestroyDeviceInfoList(h); }
};
using DevInfoSet = std::unique_ptr<void, DevInfoDeleter>;

Result<std::vector<std::uint8_t>> queryIoctl(HANDLE h, BatteryIoctl code, const void* in, DWORD inSize, DWORD outSize) {
    std::vector<std::uint8_t> out(outSize, 0);
    DWORD returned = 0;
    if (!DeviceIoControl(h, static_cast<DWORD>(code), const_cast<void*>(in), inSize, out.data(), outSize, &returned, nullptr))
        return Result<std::vector<std::uint8_t>>::fail(win32ErrorMessage(GetLastError()));
    out.resize(returned);
    return out;
}

Result<std::vector<std::uint8_t>> queryInformation(HANDLE h, ULONG tag, ULONG level, DWORD outSize) {
    const QueryInformationInput in{tag, level, 0};
    return queryIoctl(h, BatteryIoctl::QueryInformation, &in, sizeof in, outSize);
}

template <class T, class Parse>
Result<T> parsed(const Result<std::vector<std::uint8_t>>& raw, Parse parse) {
    if (!raw) return Result<T>::fail(L"Battery query failed: " + raw.error());
    return parse(std::span<const std::uint8_t>(*raw));
}

BatteryReading readOne(const std::wstring& path, std::size_t index) {
    BatteryReading r;
    r.index = index;
    const auto fail = [&](const std::wstring& why) {
        r.information = Result<power::BatteryInformation>::fail(why);
        r.status = Result<power::BatteryStatus>::fail(why);
        r.deviceName = Result<std::wstring>::fail(why);
        r.manufacturer = Result<std::wstring>::fail(why);
        r.serial = Result<std::wstring>::fail(why);
        r.manufactureDate = Result<power::ManufactureDate>::fail(why);
        return r;
    };
    // The queries only need read access; fall back to read/write only if the driver insists.
    UniqueHandle h(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                               FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!h) h.reset(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!h) return fail(L"The battery could not be opened: " + win32ErrorMessage(GetLastError()));

    const ULONG waitZero = 0;
    const auto tagReply = queryIoctl(h.get(), BatteryIoctl::QueryTag, &waitZero, sizeof waitZero, sizeof(ULONG));
    if (!tagReply || tagReply->size() < sizeof(ULONG)) return fail(L"The battery did not return a tag: " + (tagReply ? L"short reply" : tagReply.error()));
    ULONG tag = 0;
    std::memcpy(&tag, tagReply->data(), sizeof tag);
    if (tag == 0) return fail(L"The battery is not present (empty slot or removed)");  // BATTERY_TAG_INVALID

    r.information = parsed<power::BatteryInformation>(queryInformation(h.get(), tag, kInformation, 36), power::parseBatteryInformation);
    r.deviceName = parsed<std::wstring>(queryInformation(h.get(), tag, kDeviceName, 256), power::parseBatteryText);
    r.manufacturer = parsed<std::wstring>(queryInformation(h.get(), tag, kManufactureName, 256), power::parseBatteryText);
    r.serial = parsed<std::wstring>(queryInformation(h.get(), tag, kSerialNumber, 256), power::parseBatteryText);
    r.manufactureDate = parsed<power::ManufactureDate>(queryInformation(h.get(), tag, kManufactureDate, 8), power::parseManufactureDate);
    const WaitStatusInput wait{tag, 0, 0, 0, 0};
    r.status = parsed<power::BatteryStatus>(queryIoctl(h.get(), BatteryIoctl::QueryStatus, &wait, sizeof wait, 16), power::parseBatteryStatus);
    return r;
}

// Power setting GUIDs (powersetting.h): processor power management subgroup, minimum and maximum
// processor state.
constexpr GUID kProcessorSubgroup = {0x54533251, 0x82be, 0x4824, {0x96, 0xc1, 0x47, 0xb6, 0x0b, 0x74, 0x0d, 0x00}};
constexpr GUID kProcessorMinState = {0x893dee8e, 0x2bef, 0x41e0, {0x89, 0xc6, 0xb5, 0x5d, 0x09, 0x29, 0x96, 0x4c}};
constexpr GUID kProcessorMaxState = {0xbc5038f7, 0x23e0, 0x4960, {0x96, 0xda, 0x33, 0xab, 0xaf, 0x59, 0x35, 0xec}};

Result<std::uint32_t> readIndex(const GUID& plan, const GUID& setting, bool ac) {
    DWORD value = 0;
    const DWORD rc = ac ? PowerReadACValueIndex(nullptr, &plan, &kProcessorSubgroup, &setting, &value)
                        : PowerReadDCValueIndex(nullptr, &plan, &kProcessorSubgroup, &setting, &value);
    if (rc != ERROR_SUCCESS)
        return Result<std::uint32_t>::fail(std::wstring(ac ? L"PowerReadACValueIndex: " : L"PowerReadDCValueIndex: ") + win32ErrorMessage(rc));
    return static_cast<std::uint32_t>(value);
}

}  // namespace

Result<std::vector<BatteryReading>> readBatteries() {
    using R = Result<std::vector<BatteryReading>>;
    DevInfoSet set(SetupDiGetClassDevsW(&kBatteryInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE));
    if (set.get() == INVALID_HANDLE_VALUE) {
        set.release();
        return R::fail(L"SetupAPI could not list batteries: " + win32ErrorMessage(GetLastError()));
    }
    std::vector<BatteryReading> out;
    for (DWORD i = 0;; ++i) {
        SP_DEVICE_INTERFACE_DATA iface{};
        iface.cbSize = sizeof iface;
        if (!SetupDiEnumDeviceInterfaces(set.get(), nullptr, &kBatteryInterface, i, &iface)) {
            const DWORD err = GetLastError();
            if (err == ERROR_NO_MORE_ITEMS) break;
            if (out.empty()) return R::fail(L"SetupAPI stopped listing batteries: " + win32ErrorMessage(err));
            break;
        }
        DWORD needed = 0;
        SetupDiGetDeviceInterfaceDetailW(set.get(), &iface, nullptr, 0, &needed, nullptr);
        if (needed < sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W)) continue;
        std::vector<std::uint8_t> buffer(needed, 0);
        auto* detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (!SetupDiGetDeviceInterfaceDetailW(set.get(), &iface, detail, needed, nullptr, nullptr)) continue;
        out.push_back(readOne(detail->DevicePath, out.size()));
    }
    return out;
}

power::PowerSettingsSnapshot readPowerSettings() {
    power::PowerSettingsSnapshot s;

    GUID* plan = nullptr;
    if (const DWORD rc = PowerGetActiveScheme(nullptr, &plan); rc != ERROR_SUCCESS || !plan) {
        const std::wstring why = L"PowerGetActiveScheme: " + win32ErrorMessage(rc);
        s.cpuMinAcPct = s.cpuMaxAcPct = s.cpuMinDcPct = s.cpuMaxDcPct = Result<std::uint32_t>::fail(why);
    } else {
        s.cpuMinAcPct = readIndex(*plan, kProcessorMinState, true);
        s.cpuMaxAcPct = readIndex(*plan, kProcessorMaxState, true);
        s.cpuMinDcPct = readIndex(*plan, kProcessorMinState, false);
        s.cpuMaxDcPct = readIndex(*plan, kProcessorMaxState, false);
        LocalFree(plan);
    }

    // Fast Startup (hybrid boot) is a registry setting of the power manager.
    const auto fast = readRegistryInteger(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Power", L"HiberbootEnabled");
    s.fastStartup = fast ? Result<bool>(*fast != 0) : Result<bool>::fail(L"HiberbootEnabled: " + fast.error());

    // GetPwrCapabilities lives in powrprof.dll; load it by name so the build does not depend on how
    // each SDK declares it.
    const std::wstring noCaps = L"GetPwrCapabilities is not available";
    auto lib = DynamicLibrary::loadSystem(L"powrprof.dll");
    using GetCaps = BOOLEAN(WINAPI*)(PSYSTEM_POWER_CAPABILITIES);
    const auto fn = lib ? lib->proc<GetCaps>("GetPwrCapabilities") : nullptr;
    SYSTEM_POWER_CAPABILITIES caps{};
    if (!fn || !fn(&caps)) {
        const std::wstring why = !lib ? L"powrprof.dll could not be loaded: " + lib.error()
                                      : !fn ? noCaps : L"GetPwrCapabilities failed: " + win32ErrorMessage(GetLastError());
        s.hibernateFilePresent = s.sleepS1 = s.sleepS2 = s.sleepS3 = s.sleepS4 = s.modernStandby = Result<bool>::fail(why);
        return s;
    }
    s.hibernateFilePresent = caps.HiberFilePresent != 0;
    s.sleepS1 = caps.SystemS1 != 0;
    s.sleepS2 = caps.SystemS2 != 0;
    s.sleepS3 = caps.SystemS3 != 0;
    s.sleepS4 = caps.SystemS4 != 0;
    // AoAc (modern standby) follows FastSystemS4, Hiberboot and WakeAlarmPresent in the Windows SDK
    // layout; the member is read by offset because older headers name those bytes differently.
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&caps);
    s.modernStandby = bytes[offsetof(SYSTEM_POWER_CAPABILITIES, FastSystemS4) + 3] != 0;
    return s;
}

}  // namespace pchc::platform
