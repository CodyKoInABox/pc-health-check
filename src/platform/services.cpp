#include "platform/services.h"

#include <windows.h>

#include <algorithm>
#include <memory>

#include "platform/win_error.h"

namespace pchc::platform {
namespace {

using services::BinaryCheck;
using services::FileProbe;
using services::ServiceConfig;
using services::ServiceSnapshot;

constexpr DWORD kServiceTypeUserTemplate = 0x40;  // SERVICE_USER_SERVICE
constexpr DWORD kServiceTypeUserInstance = 0x80;  // SERVICE_USERSERVICE_INSTANCE
constexpr DWORD kQueryDelayedAutoStart = 3;       // SERVICE_CONFIG_DELAYED_AUTO_START_INFO
constexpr DWORD kQueryTriggerInfo = 8;            // SERVICE_CONFIG_TRIGGER_INFO

// Only the count is read, so the layout is the first field of SERVICE_TRIGGER_INFO.
struct TriggerInfoHeader {
    DWORD cTriggers;
    void* pTriggers;
    DWORD* pReserved;
};

class ScHandle {
public:
    explicit ScHandle(SC_HANDLE h = nullptr) : h_(h) {}
    ~ScHandle() {
        if (h_) CloseServiceHandle(h_);
    }
    ScHandle(const ScHandle&) = delete;
    ScHandle& operator=(const ScHandle&) = delete;
    explicit operator bool() const { return h_ != nullptr; }
    SC_HANDLE get() const { return h_; }

private:
    SC_HANDLE h_;
};

std::wstring expandVariables(const std::wstring& in) {
    const DWORD needed = ExpandEnvironmentStringsW(in.c_str(), nullptr, 0);
    if (needed == 0) return in;
    std::wstring out(needed, L'\0');
    const DWORD got = ExpandEnvironmentStringsW(in.c_str(), out.data(), needed);
    if (got == 0 || got > needed) return in;
    out.resize(got - 1);  // Drop the terminator.
    return out;
}

FileProbe probeFile(const std::wstring& path) {
    // A network path can block for a long time and says nothing about this PC: not probed.
    if (path.starts_with(L"\\\\")) return FileProbe::Error;
    const DWORD attrs = GetFileAttributesW(path.c_str());
    if (attrs != INVALID_FILE_ATTRIBUTES) return (attrs & FILE_ATTRIBUTE_DIRECTORY) ? FileProbe::NotFound : FileProbe::Found;
    switch (GetLastError()) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_NAME:  // Not a possible file name (an argument was read as part of the path).
        case ERROR_BAD_PATHNAME: return FileProbe::NotFound;
    }
    return FileProbe::Error;
}

std::wstring windowsDirectory() {
    wchar_t buf[MAX_PATH];
    const UINT n = GetWindowsDirectoryW(buf, MAX_PATH);
    return n > 0 && n < MAX_PATH ? std::wstring(buf, n) : std::wstring();
}

// Reads a QueryServiceConfig* result into a buffer that grows as Windows asks.
template <class Query>
bool queryGrowing(std::vector<BYTE>& buf, Query&& query, DWORD& error) {
    buf.assign(4096, 0);
    for (int attempt = 0; attempt < 3; ++attempt) {
        DWORD needed = 0;
        if (query(buf.data(), static_cast<DWORD>(buf.size()), &needed)) return true;
        error = GetLastError();
        if (error != ERROR_INSUFFICIENT_BUFFER || needed <= buf.size()) return false;
        buf.assign(needed, 0);
    }
    return false;
}

Result<ServiceConfig> readConfig(SC_HANDLE scm, const std::wstring& name, const std::wstring& winDir) {
    ScHandle svc(OpenServiceW(scm, name.c_str(), SERVICE_QUERY_CONFIG));
    if (!svc) return Result<ServiceConfig>::fail(L"OpenService: " + win32ErrorMessage(GetLastError()));
    std::vector<BYTE> buf;
    DWORD error = 0;
    if (!queryGrowing(buf, [&](BYTE* p, DWORD size, DWORD* needed) { return QueryServiceConfigW(svc.get(), reinterpret_cast<QUERY_SERVICE_CONFIGW*>(p), size, needed); }, error))
        return Result<ServiceConfig>::fail(L"QueryServiceConfig: " + win32ErrorMessage(error));
    const auto* cfg = reinterpret_cast<const QUERY_SERVICE_CONFIGW*>(buf.data());
    ServiceConfig out;
    out.start = services::startTypeFromDword(cfg->dwStartType);
    out.imagePath = cfg->lpBinaryPathName ? cfg->lpBinaryPathName : L"";

    if (queryGrowing(buf, [&](BYTE* p, DWORD size, DWORD* needed) { return QueryServiceConfig2W(svc.get(), kQueryDelayedAutoStart, p, size, needed); }, error))
        out.delayedAutoStart = reinterpret_cast<const SERVICE_DELAYED_AUTO_START_INFO*>(buf.data())->fDelayedAutostart != FALSE;
    if (queryGrowing(buf, [&](BYTE* p, DWORD size, DWORD* needed) { return QueryServiceConfig2W(svc.get(), kQueryTriggerInfo, p, size, needed); }, error))
        out.triggerStart = reinterpret_cast<const TriggerInfoHeader*>(buf.data())->cTriggers > 0;

    if (!out.imagePath.empty()) out.binary = services::inspectBinary(out.imagePath, winDir, expandVariables, probeFile);
    return out;
}

}  // namespace

Result<std::vector<ServiceSnapshot>> scanServices(const std::atomic<bool>* cancel) {
    using R = Result<std::vector<ServiceSnapshot>>;
    ScHandle scm(OpenSCManagerW(nullptr, SERVICES_ACTIVE_DATABASEW, SC_MANAGER_ENUMERATE_SERVICE));
    if (!scm) return R::fail(L"OpenSCManager: " + win32ErrorMessage(GetLastError()));

    std::vector<BYTE> list(256 * 1024);
    DWORD resume = 0;
    std::vector<ServiceSnapshot> out;
    for (;;) {
        DWORD needed = 0, count = 0;
        const BOOL ok = EnumServicesStatusExW(scm.get(), SC_ENUM_PROCESS_INFO, SERVICE_WIN32, SERVICE_STATE_ALL, list.data(),
                                              static_cast<DWORD>(list.size()), &needed, &count, &resume, nullptr);
        const DWORD error = ok ? ERROR_SUCCESS : GetLastError();
        if (!ok && error != ERROR_MORE_DATA) return R::fail(L"EnumServicesStatusEx: " + win32ErrorMessage(error));
        const auto* entries = reinterpret_cast<const ENUM_SERVICE_STATUS_PROCESSW*>(list.data());
        for (DWORD i = 0; i < count; ++i) {
            const ENUM_SERVICE_STATUS_PROCESSW& e = entries[i];
            ServiceSnapshot s;
            s.name = e.lpServiceName ? e.lpServiceName : L"";
            s.displayName = e.lpDisplayName ? e.lpDisplayName : L"";
            s.state = services::runStateFromDword(e.ServiceStatusProcess.dwCurrentState);
            s.win32ExitCode = e.ServiceStatusProcess.dwWin32ExitCode;
            s.specificExitCode = e.ServiceStatusProcess.dwServiceSpecificExitCode;
            s.perUserInstance = (e.ServiceStatusProcess.dwServiceType & (kServiceTypeUserTemplate | kServiceTypeUserInstance)) != 0;
            if (s.win32ExitCode != 0) s.exitText = win32ErrorMessage(s.win32ExitCode);
            out.push_back(std::move(s));
        }
        if (ok) break;
    }

    const std::wstring winDir = windowsDirectory();
    for (ServiceSnapshot& s : out) {
        if (cancel && cancel->load(std::memory_order_relaxed)) return R::fail(L"cancelled");
        if (s.perUserInstance) {
            s.config = Result<ServiceConfig>::fail(L"per-user service");
            continue;
        }
        s.config = readConfig(scm.get(), s.name, winDir);
    }
    std::sort(out.begin(), out.end(), [](const ServiceSnapshot& a, const ServiceSnapshot& b) { return a.name < b.name; });
    return out;
}

}  // namespace pchc::platform
