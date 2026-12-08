#include "platform/config_state.h"

#include <windows.h>

#include <cfgmgr32.h>
#include <shlobj.h>
#include <taskschd.h>

#include "core/text.h"
#include "platform/com.h"
#include "platform/device_props.h"
#include "platform/dll.h"
#include "platform/registry.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

using config::StartupEntry;
using config::StartupKind;
using config::StartupSource;

constexpr const wchar_t* kRunKey = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr const wchar_t* kRunOnceKey = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\RunOnce";
constexpr const wchar_t* kApprovedKey = L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\";

// Task Manager's switch for one entry; no record means enabled.
bool approved(RegHive hive, const wchar_t* list, const std::wstring& name) {
    if (!list) return true;
    const auto key = RegKey::open(hive, std::wstring(kApprovedKey) + list);
    if (!key) return true;
    const auto raw = key->readRaw(name);
    if (!raw) return true;
    return config::approvedEnabled(raw->data).value_or(true);
}

struct RunSpec {
    RegHive hive;
    const wchar_t* key;
    RegView view;
    const wchar_t* label;
    StartupKind kind;
    const wchar_t* approvedList;  // StartupApproved subkey, nullptr for RunOnce (no switch).
};

StartupSource readRunKey(const RunSpec& s) {
    StartupSource out{s.label, s.kind, {}};
    const auto key = RegKey::open(s.hive, s.key, s.view);
    if (!key) {
        out.entries = isRegistryMissing(key.error()) ? Result<std::vector<StartupEntry>>(std::vector<StartupEntry>{})
                                                     : Result<std::vector<StartupEntry>>::fail(key.error());
        return out;
    }
    const auto names = key->valueNames();
    if (!names) {
        out.entries = Result<std::vector<StartupEntry>>::fail(names.error());
        return out;
    }
    std::vector<StartupEntry> list;
    for (const std::wstring& name : *names) {
        if (name.empty()) continue;  // The key's default value is not a startup entry.
        const auto command = key->readString(name);
        list.push_back({name, command ? *command : L"(" + command.error() + L")", s.kind, approved(s.hive, s.approvedList, name)});
    }
    out.entries = std::move(list);
    return out;
}

// FOLDERID_Startup / FOLDERID_CommonStartup (knownfolders.h), spelled out so no uuid library
// entry is needed.
constexpr GUID kUserStartup{0xb97d20bb, 0xf46a, 0x4c97, {0xba, 0x10, 0x5e, 0x36, 0x08, 0x43, 0x08, 0x54}};
constexpr GUID kCommonStartup{0x82a5ea35, 0xd9cd, 0x47c5, {0x96, 0x29, 0xe1, 0x5d, 0x2f, 0x71, 0x4e, 0x6e}};

StartupSource readStartupFolder(const GUID& folder, RegHive approvedHive, const wchar_t* label) {
    using R = Result<std::vector<StartupEntry>>;
    StartupSource out{label, StartupKind::StartupFolder, {}};
    PWSTR raw = nullptr;
    const HRESULT hr = SHGetKnownFolderPath(folder, 0, nullptr, &raw);
    if (FAILED(hr)) {
        CoTaskMemFree(raw);
        out.entries = R::fail(L"Folder not found: " + hresultMessage(hr));
        return out;
    }
    const std::wstring path(raw);
    CoTaskMemFree(raw);
    WIN32_FIND_DATAW fd{};
    HANDLE find = FindFirstFileExW((path + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        out.entries = err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND ? R(std::vector<StartupEntry>{})
                                                                                   : R::fail(path + L": " + win32ErrorMessage(err));
        return out;
    }
    std::vector<StartupEntry> list;
    do {
        const std::wstring name = fd.cFileName;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (equalsNoCase(name, L"desktop.ini")) continue;
        list.push_back({name, path + L"\\" + name, StartupKind::StartupFolder, approved(approvedHive, L"StartupFolder", name)});
    } while (FindNextFileW(find, &fd) && list.size() < 500);
    FindClose(find);
    out.entries = std::move(list);
    return out;
}

std::wstring take(BSTR b) {
    std::wstring s = b ? std::wstring(b, SysStringLen(b)) : std::wstring();
    SysFreeString(b);
    return s;
}

// CLSID_TaskScheduler (taskschd.h), spelled out like the other CLSIDs.
constexpr CLSID kTaskScheduler{0x0f87369f, 0xa4e5, 0x4cfc, {0xbd, 0x3e, 0x73, 0xe6, 0x15, 0x45, 0x72, 0xdd}};
constexpr int kMaxTaskDepth = 8;
constexpr std::size_t kMaxTasks = 4000;

VARIANT index(LONG i) {
    VARIANT v;
    VariantInit(&v);
    v.vt = VT_I4;
    v.lVal = i;
    return v;
}

// First action's program and arguments, or a description of a non-program action.
std::wstring taskCommand(ITaskDefinition* def) {
    ComPtr<IActionCollection> actions;
    LONG count = 0;
    if (FAILED(def->get_Actions(actions.put())) || FAILED(actions->get_Count(&count)) || count < 1) return L"";
    ComPtr<IAction> action;
    if (FAILED(actions->get_Item(1, action.put()))) return L"";
    ComPtr<IExecAction> exec;
    if (FAILED(action->QueryInterface(__uuidof(IExecAction), exec.putVoid()))) return L"(not a program: COM handler or message)";
    BSTR path = nullptr, args = nullptr;
    exec->get_Path(&path);
    exec->get_Arguments(&args);
    std::wstring out = take(path);
    const std::wstring a = take(args);
    if (!a.empty()) out += L" " + a;
    return out;
}

// nullopt = no logon trigger; otherwise whether the trigger is enabled.
std::optional<bool> logonTrigger(ITaskDefinition* def) {
    ComPtr<ITriggerCollection> triggers;
    LONG count = 0;
    if (FAILED(def->get_Triggers(triggers.put())) || FAILED(triggers->get_Count(&count))) return std::nullopt;
    std::optional<bool> found;
    for (LONG i = 1; i <= count; ++i) {
        ComPtr<ITrigger> t;
        TASK_TRIGGER_TYPE2 type{};
        if (FAILED(triggers->get_Item(i, t.put())) || FAILED(t->get_Type(&type)) || type != TASK_TRIGGER_LOGON) continue;
        VARIANT_BOOL on = VARIANT_FALSE;
        t->get_Enabled(&on);
        found = found.value_or(false) || on != VARIANT_FALSE;
    }
    return found;
}

void walkFolder(ITaskFolder* folder, int depth, std::vector<StartupEntry>& out, std::size_t& visited) {
    ComPtr<IRegisteredTaskCollection> tasks;
    LONG count = 0;
    if (SUCCEEDED(folder->GetTasks(TASK_ENUM_HIDDEN, tasks.put())) && SUCCEEDED(tasks->get_Count(&count))) {
        for (LONG i = 1; i <= count && visited < kMaxTasks; ++i, ++visited) {
            ComPtr<IRegisteredTask> task;
            if (FAILED(tasks->get_Item(index(i), task.put()))) continue;
            BSTR rawPath = nullptr;
            task->get_Path(&rawPath);
            const std::wstring path = take(rawPath);
            if (config::isWindowsTaskPath(path)) continue;
            ComPtr<ITaskDefinition> def;
            if (FAILED(task->get_Definition(def.put()))) continue;
            const auto trigger = logonTrigger(def.get());
            if (!trigger) continue;
            VARIANT_BOOL enabled = VARIANT_FALSE;
            task->get_Enabled(&enabled);
            out.push_back({path, taskCommand(def.get()), StartupKind::LogonTask, enabled != VARIANT_FALSE && *trigger});
        }
    }
    if (depth >= kMaxTaskDepth) return;
    ComPtr<ITaskFolderCollection> folders;
    if (FAILED(folder->GetFolders(0, folders.put())) || FAILED(folders->get_Count(&count))) return;
    for (LONG i = 1; i <= count && visited < kMaxTasks; ++i) {
        ComPtr<ITaskFolder> sub;
        if (FAILED(folders->get_Item(index(i), sub.put()))) continue;
        BSTR rawPath = nullptr;
        sub->get_Path(&rawPath);
        if (config::isWindowsTaskPath(take(rawPath) + L"\\")) continue;  // Windows' own tasks: not walked at all.
        walkFolder(sub.get(), depth + 1, out, visited);
    }
}

// Display modes ------------------------------------------------------------------------------

config::DisplayMode modeOf(const DEVMODEW& dm) {
    return {dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency, (dm.dmDisplayFlags & DM_INTERLACED) != 0};
}

struct MonitorDpi {
    const wchar_t* device;
    HMONITOR found = nullptr;
};

BOOL CALLBACK findMonitor(HMONITOR m, HDC, LPRECT, LPARAM param) {
    auto* q = reinterpret_cast<MonitorDpi*>(param);
    MONITORINFOEXW info{};
    info.cbSize = sizeof info;
    if (GetMonitorInfoW(m, &info) && std::wstring_view(info.szDevice) == q->device) {
        q->found = m;
        return FALSE;
    }
    return TRUE;
}

using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);

std::optional<std::uint32_t> monitorDpi(const wchar_t* device, GetDpiForMonitorFn getDpi) {
    if (!getDpi) return std::nullopt;
    MonitorDpi q{device};
    EnumDisplayMonitors(nullptr, nullptr, findMonitor, reinterpret_cast<LPARAM>(&q));
    UINT x = 0, y = 0;
    if (!q.found || FAILED(getDpi(q.found, 0 /* MDT_EFFECTIVE_DPI */, &x, &y)) || x == 0) return std::nullopt;
    return x;
}

// Optional DWORD: nullopt when the value or key does not exist (Windows' default applies).
config::OptionalSetting optionalDword(RegHive hive, const wchar_t* key, const wchar_t* name) {
    const auto v = readRegistryInteger(hive, key, name);
    if (v) return std::optional<std::int64_t>(*v);
    if (isRegistryMissing(v.error())) return std::optional<std::int64_t>();
    return config::OptionalSetting::fail(v.error());
}

// GUID_DEVCLASS_SCSIADAPTER (devguid.h): "Storage controllers", where NVMe controllers live.
constexpr GUID kStorageControllerClass{0x4d36e97b, 0xe325, 0x11ce, {0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18}};

bool isNvme(const std::vector<std::wstring>& compatibleIds) {
    constexpr std::wstring_view kClass = L"PCI\\CC_0108";
    for (const std::wstring& id : compatibleIds)
        if (id.size() >= kClass.size() && equalsNoCase(std::wstring_view(id).substr(0, kClass.size()), kClass)) return true;
    return false;
}

// Friendly name of the first child device (the disk behind the controller), or "".
std::wstring childName(DEVINST parent) {
    DEVINST child = 0;
    if (CM_Get_Child(&child, parent, 0) != CR_SUCCESS) return L"";
    for (int guard = 0; guard < 16; ++guard) {
        DEVPROPTYPE type = 0;
        wchar_t buf[256]{};
        ULONG size = sizeof buf;
        if (CM_Get_DevNode_PropertyW(child, &devprop::kFriendlyName, &type, reinterpret_cast<PBYTE>(buf), &size, 0) == CR_SUCCESS &&
            type == DEVPROP_TYPE_STRING && buf[0])
            return buf;
        if (CM_Get_Sibling(&child, child, 0) != CR_SUCCESS) break;
    }
    return L"";
}

}  // namespace

std::vector<StartupSource> readStartupRegistryAndFolders() {
    using RH = RegHive;
    using RV = RegView;
    constexpr RunSpec kSpecs[] = {
        {RH::CurrentUser, kRunKey, RV::Wow64_64, L"HKCU Run", StartupKind::RunKey, L"Run"},
        {RH::CurrentUser, kRunOnceKey, RV::Wow64_64, L"HKCU RunOnce", StartupKind::RunOnceKey, nullptr},
        {RH::LocalMachine, kRunKey, RV::Wow64_64, L"HKLM Run", StartupKind::RunKey, L"Run"},
        {RH::LocalMachine, kRunKey, RV::Wow64_32, L"HKLM Run (32-bit)", StartupKind::RunKey, L"Run32"},
        {RH::LocalMachine, kRunOnceKey, RV::Wow64_64, L"HKLM RunOnce", StartupKind::RunOnceKey, nullptr},
        {RH::LocalMachine, kRunOnceKey, RV::Wow64_32, L"HKLM RunOnce (32-bit)", StartupKind::RunOnceKey, nullptr},
    };
    std::vector<StartupSource> out;
    for (const RunSpec& s : kSpecs) out.push_back(readRunKey(s));
    out.push_back(readStartupFolder(kUserStartup, RH::CurrentUser, L"Startup folder (this user)"));
    out.push_back(readStartupFolder(kCommonStartup, RH::LocalMachine, L"Startup folder (all users)"));
    return out;
}

StartupSource readLogonTasks() {
    using R = Result<std::vector<StartupEntry>>;
    StartupSource out{L"Task Scheduler (logon)", StartupKind::LogonTask, {}};
    ComPtr<ITaskService> service;
    HRESULT hr = CoCreateInstance(kTaskScheduler, nullptr, CLSCTX_INPROC_SERVER, __uuidof(ITaskService), service.putVoid());
    if (FAILED(hr)) {
        out.entries = R::fail(L"Task Scheduler is not available: " + hresultMessage(hr));
        return out;
    }
    VARIANT empty;
    VariantInit(&empty);
    hr = service->Connect(empty, empty, empty, empty);  // Local computer, current user.
    if (FAILED(hr)) {
        out.entries = R::fail(L"Task Scheduler connection failed: " + hresultMessage(hr));
        return out;
    }
    ComPtr<ITaskFolder> root;
    const Bstr rootPath(L"\\");
    hr = service->GetFolder(rootPath.get(), root.put());
    if (FAILED(hr)) {
        out.entries = R::fail(L"Task Scheduler root folder: " + hresultMessage(hr));
        return out;
    }
    std::vector<StartupEntry> list;
    std::size_t visited = 0;
    walkFolder(root.get(), 0, list, visited);
    out.entries = std::move(list);
    return out;
}

Result<std::vector<config::DisplayReading>> readDisplays() {
    using R = Result<std::vector<config::DisplayReading>>;
    auto shcore = DynamicLibrary::loadSystem(L"shcore.dll");
    const GetDpiForMonitorFn getDpi = shcore ? shcore->proc<GetDpiForMonitorFn>("GetDpiForMonitor") : nullptr;
    std::vector<config::DisplayReading> out;
    for (DWORD i = 0; i < 64; ++i) {
        DISPLAY_DEVICEW dd{};
        dd.cb = sizeof dd;
        if (!EnumDisplayDevicesW(nullptr, i, &dd, 0)) break;
        if (!(dd.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || (dd.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER)) continue;
        DEVMODEW dm{};
        dm.dmSize = sizeof dm;
        if (!EnumDisplaySettingsExW(dd.DeviceName, ENUM_CURRENT_SETTINGS, &dm, 0)) continue;
        config::DisplayReading r;
        r.device = dd.DeviceName;
        r.adapter = dd.DeviceString;
        r.primary = (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
        r.current = modeOf(dm);
        DISPLAY_DEVICEW mon{};
        mon.cb = sizeof mon;
        if (EnumDisplayDevicesW(dd.DeviceName, 0, &mon, 0)) r.monitor = mon.DeviceString;
        for (DWORD m = 0; m < 4000; ++m) {
            DEVMODEW mode{};
            mode.dmSize = sizeof mode;
            if (!EnumDisplaySettingsExW(dd.DeviceName, m, &mode, 0)) break;  // Without EDS_RAWMODE: modes the monitor accepts.
            r.modes.push_back(modeOf(mode));
        }
        r.dpi = monitorDpi(dd.DeviceName, getDpi);
        out.push_back(std::move(r));
    }
    if (out.empty()) return R::fail(L"No display is attached to this desktop session");
    return out;
}

config::GraphicsSettings readGraphicsSettings() {
    config::GraphicsSettings g;
    g.visualEffects = optionalDword(RegHive::CurrentUser, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\VisualEffects",
                                    L"VisualFXSetting");
    g.gameMode = optionalDword(RegHive::CurrentUser, L"Software\\Microsoft\\GameBar", L"AutoGameModeEnabled");
    g.gpuScheduling = optionalDword(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Control\\GraphicsDrivers", L"HwSchMode");
    return g;
}

Result<std::vector<config::NvmeLink>> listNvmeLinks() {
    using R = Result<std::vector<config::NvmeLink>>;
    using namespace devprop;
    HDEVINFO set = SetupDiGetClassDevsW(&kStorageControllerClass, nullptr, nullptr, DIGCF_PRESENT);
    if (set == INVALID_HANDLE_VALUE) return R::fail(L"Storage controllers could not be listed: " + win32ErrorMessage(GetLastError()));
    std::vector<config::NvmeLink> out;
    for (DWORD i = 0;; ++i) {
        SP_DEVINFO_DATA dev{};
        dev.cbSize = sizeof dev;
        if (!SetupDiEnumDeviceInfo(set, i, &dev)) break;
        if (!isNvme(plain(stringList(set, dev, kCompatibleIds)).value_or(std::vector<std::wstring>{}))) continue;
        config::NvmeLink l;
        l.controller = plain(string(set, dev, kDeviceDesc)).value_or(L"NVMe controller");
        l.drive = childName(dev.DevInst);
        l.width = uint32(set, dev, kCurrentLinkWidth);
        l.maxWidth = uint32(set, dev, kMaxLinkWidth);
        l.speed = uint32(set, dev, kCurrentLinkSpeed);
        l.maxSpeed = uint32(set, dev, kMaxLinkSpeed);
        out.push_back(std::move(l));
    }
    SetupDiDestroyDeviceInfoList(set);
    return out;
}

}  // namespace pchc::platform
