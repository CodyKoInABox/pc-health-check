#include "platform/devices.h"

#include <windows.h>

#include <cfgmgr32.h>
#include <setupapi.h>

#include <cstring>
#include <memory>

#include "core/text.h"
#include "platform/registry.h"
#include "platform/win_error.h"
#include "platform/wmi.h"

namespace pchc::platform {
namespace {

using devices::DeviceSnapshot;

// Property keys are spelled out (GUID, id) so no header needs INITGUID. Values from devpkey.h.
constexpr DEVPROPKEY kClassKey = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 9};
constexpr DEVPROPKEY kDeviceDescKey = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 2};
constexpr DEVPROPKEY kHardwareIdsKey = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 3};
constexpr DEVPROPKEY kDriverKeyKey = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 11};
constexpr DEVPROPKEY kManufacturerKey = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 13};
constexpr DEVPROPKEY kFriendlyNameKey = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 14};
constexpr DEVPROPKEY kEnumeratorKey = {{0xa45c254e, 0xdf1c, 0x4efd, {0x80, 0x20, 0x67, 0xd1, 0x46, 0xa8, 0x50, 0xe0}}, 24};
constexpr DEVPROPKEY kDriverDateKey = {{0xa8b865dd, 0x2e3d, 0x4094, {0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd5}}, 2};
constexpr DEVPROPKEY kDriverVersionKey = {{0xa8b865dd, 0x2e3d, 0x4094, {0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd5}}, 3};
constexpr DEVPROPKEY kDriverInfPathKey = {{0xa8b865dd, 0x2e3d, 0x4094, {0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd5}}, 5};
constexpr DEVPROPKEY kDriverProviderKey = {{0xa8b865dd, 0x2e3d, 0x4094, {0xad, 0x97, 0xe5, 0x93, 0xa7, 0x0c, 0x75, 0xd5}}, 9};

struct DevInfoDeleter {
    void operator()(void* h) const { SetupDiDestroyDeviceInfoList(h); }
};
using DevInfoSet = std::unique_ptr<void, DevInfoDeleter>;

bool readProperty(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key, DEVPROPTYPE& type, std::vector<BYTE>& bytes) {
    bytes.assign(512, 0);
    for (int attempt = 0; attempt < 2; ++attempt) {
        DWORD required = 0;
        if (SetupDiGetDevicePropertyW(set, &dev, &key, &type, bytes.data(), static_cast<DWORD>(bytes.size()), &required, 0)) {
            bytes.resize(required ? required : bytes.size());
            return true;
        }
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || required <= bytes.size()) return false;
        bytes.assign(required, 0);
    }
    return false;
}

std::wstring trimNul(const std::wstring& s) {
    std::size_t n = s.size();
    while (n > 0 && s[n - 1] == L'\0') --n;
    return s.substr(0, n);
}

std::wstring readString(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    std::vector<BYTE> b;
    if (!readProperty(set, dev, key, type, b) || type != DEVPROP_TYPE_STRING) return {};
    return trimNul(std::wstring(reinterpret_cast<const wchar_t*>(b.data()), b.size() / sizeof(wchar_t)));
}

std::vector<std::wstring> readStringList(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    std::vector<BYTE> b;
    std::vector<std::wstring> out;
    if (!readProperty(set, dev, key, type, b) || type != DEVPROP_TYPE_STRING_LIST) return out;
    const wchar_t* p = reinterpret_cast<const wchar_t*>(b.data());
    const wchar_t* end = p + b.size() / sizeof(wchar_t);
    while (p < end && *p) {
        const std::size_t n = wcsnlen(p, static_cast<std::size_t>(end - p));
        out.emplace_back(p, n);
        p += n + 1;
    }
    return out;
}

std::optional<std::int64_t> readFileTimeMs(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    DEVPROPTYPE type = 0;
    std::vector<BYTE> b;
    if (!readProperty(set, dev, key, type, b) || type != DEVPROP_TYPE_FILETIME || b.size() < sizeof(FILETIME)) return std::nullopt;
    FILETIME ft;
    std::memcpy(&ft, b.data(), sizeof ft);
    const std::uint64_t ticks = (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr std::uint64_t kUnixEpoch = 116444736000000000ULL;  // 1601 -> 1970 in 100 ns ticks.
    if (ticks < kUnixEpoch) return std::nullopt;
    return static_cast<std::int64_t>((ticks - kUnixEpoch) / 10000);
}

std::wstring lowerKey(const std::wstring& s) {
    std::wstring out = s;
    for (wchar_t& c : out)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c + (L'a' - L'A'));
    return out;
}

Result<std::int64_t> intOf(const WmiRow& row, std::wstring_view name) {
    const Value* v = row.find(name);
    if (!v) return Result<std::int64_t>::fail(L"Windows did not report " + std::wstring(name));
    if (const auto* u = std::get_if<Unavailable>(v)) return Result<std::int64_t>::fail(u->reason);
    if (const auto* i = std::get_if<std::int64_t>(v)) return *i;
    return Result<std::int64_t>::fail(std::wstring(name) + L" is not a number");
}

Result<std::uint64_t> uintOf(const WmiRow& row, std::wstring_view name) {
    const Value* v = row.find(name);
    if (!v) return Result<std::uint64_t>::fail(L"Windows did not report " + std::wstring(name));
    if (const auto* u = std::get_if<Unavailable>(v)) return Result<std::uint64_t>::fail(u->reason);
    if (const auto* i = std::get_if<std::int64_t>(v)) {
        if (*i < 0) return Result<std::uint64_t>::fail(std::wstring(name) + L" is negative");
        return static_cast<std::uint64_t>(*i);
    }
    if (const auto* s = std::get_if<std::wstring>(v))  // CIM uint64 above INT64_MAX arrives as text.
        if (const auto n = parseUInt64(*s)) return *n;
    return Result<std::uint64_t>::fail(std::wstring(name) + L" is not a number");
}

std::optional<bool> boolOf(const WmiRow& row, std::wstring_view name) {
    const Value* v = row.find(name);
    if (!v) return std::nullopt;
    if (const auto* b = std::get_if<bool>(v)) return *b;
    return std::nullopt;
}

std::wstring stringOf(const WmiRow& row, std::wstring_view name) {
    const Value* v = row.find(name);
    if (!v) return {};
    if (const auto* s = std::get_if<std::wstring>(v)) return *s;
    return {};
}

}  // namespace

Result<std::vector<PresentDevice>> enumeratePresentDevices() {
    DevInfoSet set(SetupDiGetClassDevsW(nullptr, nullptr, nullptr, DIGCF_PRESENT | DIGCF_ALLCLASSES));
    if (set.get() == INVALID_HANDLE_VALUE) {
        set.release();
        return Result<std::vector<PresentDevice>>::fail(L"SetupAPI could not list devices: " + win32ErrorMessage(GetLastError()));
    }
    std::vector<PresentDevice> out;
    for (DWORD index = 0;; ++index) {
        SP_DEVINFO_DATA dev{};
        dev.cbSize = sizeof dev;
        if (!SetupDiEnumDeviceInfo(set.get(), index, &dev)) {
            const DWORD err = GetLastError();
            if (err == ERROR_NO_MORE_ITEMS) break;
            if (out.empty()) return Result<std::vector<PresentDevice>>::fail(L"SetupAPI stopped listing devices: " + win32ErrorMessage(err));
            break;  // Keep what was read; the list is cut short rather than wrong.
        }
        PresentDevice p;
        DeviceSnapshot& s = p.snapshot;

        wchar_t id[MAX_DEVICE_ID_LEN] = {};
        if (SetupDiGetDeviceInstanceIdW(set.get(), &dev, id, MAX_DEVICE_ID_LEN, nullptr)) s.instanceId = id;
        if (s.instanceId.empty()) continue;  // Cannot be identified or compared; skip it.

        s.className = readString(set.get(), dev, kClassKey);
        s.name = readString(set.get(), dev, kFriendlyNameKey);
        if (s.name.empty()) s.name = readString(set.get(), dev, kDeviceDescKey);
        s.manufacturer = readString(set.get(), dev, kManufacturerKey);
        s.hardwareIds = readStringList(set.get(), dev, kHardwareIdsKey);
        s.enumerator = readString(set.get(), dev, kEnumeratorKey);
        s.driverProvider = readString(set.get(), dev, kDriverProviderKey);
        s.driverVersion = readString(set.get(), dev, kDriverVersionKey);
        s.infName = readString(set.get(), dev, kDriverInfPathKey);
        s.driverDateUnixMs = readFileTimeMs(set.get(), dev, kDriverDateKey);
        p.driverKey = readString(set.get(), dev, kDriverKeyKey);

        ULONG status = 0, problem = 0;
        const CONFIGRET cr = CM_Get_DevNode_Status(&status, &problem, dev.DevInst, 0);
        if (cr == CR_SUCCESS)
            s.problemCode = (status & DN_HAS_PROBLEM) ? static_cast<std::uint32_t>(problem) : 0u;
        else
            s.problemCode = Result<std::uint32_t>::fail(L"Device Manager did not return a status (CONFIGRET " +
                                                        std::to_wstring(static_cast<unsigned long>(cr)) + L")");
        out.push_back(std::move(p));
    }
    return out;
}

Result<std::unordered_map<std::wstring, devices::DriverSignature>> readDriverSignatures() {
    using R = Result<std::unordered_map<std::wstring, devices::DriverSignature>>;
    auto conn = WmiConnection::connect();
    if (!conn) return R::fail(L"WMI is not available: " + conn.error());
    WmiQueryOptions options;
    options.maxRows = 16384;
    options.timeoutMs = 30000;
    auto rows = conn->query(L"SELECT DeviceID, IsSigned, Signer FROM Win32_PnPSignedDriver", options);
    if (!rows) return R::fail(L"Win32_PnPSignedDriver could not be read: " + rows.error());
    std::unordered_map<std::wstring, devices::DriverSignature> out;
    for (const WmiRow& row : rows->rows) {
        const std::wstring id = stringOf(row, L"DeviceID");
        const auto isSigned = boolOf(row, L"IsSigned");
        if (id.empty() || !isSigned) continue;  // No verdict for this row; do not guess one.
        devices::DriverSignature sig;
        sig.isSigned = *isSigned;
        sig.signer = stringOf(row, L"Signer");
        out.emplace(lowerKey(id), std::move(sig));
    }
    return out;
}

Result<std::unordered_map<std::wstring, devices::NetworkSnapshot>> readNetworkLinks() {
    using R = Result<std::unordered_map<std::wstring, devices::NetworkSnapshot>>;
    auto conn = WmiConnection::connect(L"ROOT\\StandardCimv2");
    if (!conn) return R::fail(L"The network adapter provider is not available: " + conn.error());
    auto rows = conn->query(L"SELECT * FROM MSFT_NetAdapter");
    if (!rows) return R::fail(L"MSFT_NetAdapter could not be read: " + rows.error());
    std::unordered_map<std::wstring, devices::NetworkSnapshot> out;
    for (const WmiRow& row : rows->rows) {
        const std::wstring id = stringOf(row, L"PnPDeviceID");
        if (id.empty()) continue;
        devices::NetAdapterRow a;
        a.physicalMedium = intOf(row, L"NdisPhysicalMedium");
        a.isVirtual = boolOf(row, L"Virtual");
        a.mediaState = intOf(row, L"MediaConnectionState");
        if (const auto d = boolOf(row, L"FullDuplex")) a.fullDuplex = *d;
        a.speedBitsPerSecond = uintOf(row, L"Speed");
        if (!a.speedBitsPerSecond) a.speedBitsPerSecond = uintOf(row, L"ReceiveLinkSpeed");
        out.emplace(lowerKey(id), devices::networkFromAdapter(a));
    }
    return out;
}

SpeedSetting readSpeedSetting(const std::wstring& driverKey) {
    SpeedSetting s;
    s.maxSpeedMbps = Result<std::uint64_t>::fail(L"The driver does not list the speeds it supports");
    if (driverKey.empty()) return s;
    auto key = RegKey::open(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Control\\Class\\" + driverKey);
    if (!key) {
        s.maxSpeedMbps = Result<std::uint64_t>::fail(L"The driver's settings could not be opened: " + key.error());
        return s;
    }
    if (auto current = key->readString(L"*SpeedDuplex"))
        if (const auto n = parseInt64(trim(*current))) s.forced = *n != 0;
    auto enumKey = key->openSubKey(L"Ndi\\params\\*SpeedDuplex\\enum");
    if (!enumKey) return s;
    auto names = enumKey->valueNames();
    if (!names) return s;
    std::vector<std::pair<std::wstring, std::wstring>> options;
    for (const std::wstring& name : *names)
        if (auto text = enumKey->readString(name)) options.emplace_back(name, *text);
    if (const auto fastest = devices::maxSpeedFromOptions(options))
        s.maxSpeedMbps = *fastest;
    else
        s.maxSpeedMbps = Result<std::uint64_t>::fail(L"The driver's speed options do not name a speed");
    return s;
}

}  // namespace pchc::platform
