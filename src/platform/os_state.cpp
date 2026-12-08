#include "platform/os_state.h"

#include <windows.h>

#include <algorithm>
#include <optional>
#include <vector>

#include "core/text.h"
#include "platform/handle.h"
#include "platform/registry.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

// Key presence without reading anything: absent = false, other errors = the reason.
Result<bool> keyExists(const wchar_t* subKey) {
    HKEY key = nullptr;
    const LSTATUS s = RegOpenKeyExW(HKEY_LOCAL_MACHINE, subKey, 0, KEY_READ | KEY_WOW64_64KEY, &key);
    if (s == ERROR_SUCCESS) {
        RegCloseKey(key);
        return true;
    }
    if (s == ERROR_FILE_NOT_FOUND || s == ERROR_PATH_NOT_FOUND) return false;
    return Result<bool>::fail(L"HKLM\\" + std::wstring(subKey) + L": " + win32ErrorMessage(static_cast<DWORD>(s)));
}

Result<bool> pendingFileRenames() {
    auto key = RegKey::open(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager");
    if (!key) return Result<bool>::fail(key.error());
    for (const wchar_t* name : {L"PendingFileRenameOperations", L"PendingFileRenameOperations2"}) {
        auto raw = key->readRaw(name);
        if (!raw) {
            if (raw.error().find(L"does not exist") != std::wstring::npos) continue;
            return Result<bool>::fail(raw.error());
        }
        for (std::size_t i = 0; i + 1 < raw->data.size(); i += 2)
            if (raw->data[i] != 0 || raw->data[i + 1] != 0) return true;  // Not just terminators.
    }
    return false;
}

Result<bool> computerRename() {
    auto active = readRegistryString(RegHive::LocalMachine,
                                     L"SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ActiveComputerName", L"ComputerName");
    auto pending =
        readRegistryString(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Control\\ComputerName\\ComputerName", L"ComputerName");
    if (!active) return Result<bool>::fail(active.error());
    if (!pending) return Result<bool>::fail(pending.error());
    return !equalsNoCase(*active, *pending);
}

std::optional<std::int64_t> optionalInteger(const RegKey& key, const wchar_t* name) {
    auto v = key.readInteger(name);
    if (v) return *v;
    return std::nullopt;  // Missing (Windows default) or unexpected type.
}

}  // namespace

os::PendingRestart readPendingRestart() {
    os::PendingRestart r;
    r.servicing = keyExists(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Component Based Servicing\\RebootPending");
    r.windowsUpdate = keyExists(L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WindowsUpdate\\Auto Update\\RebootRequired");
    r.fileRenames = pendingFileRenames();
    r.computerRename = computerRename();
    return r;
}

Result<std::int64_t> readServiceStartType(const wchar_t* serviceName) {
    return readRegistryInteger(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Services\\" + std::wstring(serviceName),
                               L"Start");
}

Result<os::UacValues> readUacValues() {
    auto key = RegKey::open(RegHive::LocalMachine, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Policies\\System");
    if (!key) return Result<os::UacValues>::fail(key.error());
    os::UacValues v;
    v.enableLua = optionalInteger(*key, L"EnableLUA");
    v.consentPromptAdmin = optionalInteger(*key, L"ConsentPromptBehaviorAdmin");
    v.promptOnSecureDesktop = optionalInteger(*key, L"PromptOnSecureDesktop");
    return v;
}

std::wstring windowsDirectory() {
    wchar_t buf[MAX_PATH];
    const UINT n = GetWindowsDirectoryW(buf, MAX_PATH);
    return n > 0 && n < MAX_PATH ? std::wstring(buf, n) : std::wstring(L"C:\\Windows");
}

Result<std::wstring> readCbsLogTail(std::size_t maxBytes) {
    const std::wstring path = windowsDirectory() + L"\\Logs\\CBS\\CBS.log";
    UniqueHandle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                  nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!file) return Result<std::wstring>::fail(path + L": " + win32ErrorMessage(GetLastError()));
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file.get(), &size)) return Result<std::wstring>::fail(path + L": " + win32ErrorMessage(GetLastError()));
    const auto total = static_cast<std::uint64_t>(size.QuadPart);
    const std::uint64_t start = total > maxBytes ? total - maxBytes : 0;
    LARGE_INTEGER offset{};
    offset.QuadPart = static_cast<LONGLONG>(start);
    if (!SetFilePointerEx(file.get(), offset, nullptr, FILE_BEGIN))
        return Result<std::wstring>::fail(path + L": " + win32ErrorMessage(GetLastError()));
    std::string bytes(static_cast<std::size_t>(total - start), '\0');
    std::size_t got = 0;
    while (got < bytes.size()) {
        DWORD n = 0;
        const DWORD want = static_cast<DWORD>(std::min<std::size_t>(bytes.size() - got, 1u << 20));
        if (!ReadFile(file.get(), bytes.data() + got, want, &n, nullptr))
            return Result<std::wstring>::fail(path + L": " + win32ErrorMessage(GetLastError()));
        if (n == 0) break;
        got += n;
    }
    bytes.resize(got);
    return utf8ToWide(bytes);
}

os::TempFolder measureFolder(std::wstring label, std::wstring path, std::size_t maxFiles, unsigned maxMs) {
    os::TempFolder t;
    t.label = std::move(label);
    t.path = path;
    const ULONGLONG deadline = GetTickCount64() + maxMs;
    std::uint64_t bytes = 0;
    std::vector<std::wstring> stack{path};
    bool first = true;
    while (!stack.empty()) {
        const std::wstring dir = std::move(stack.back());
        stack.pop_back();
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileExW((dir + L"\\*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr,
                                    FIND_FIRST_EX_LARGE_FETCH);
        if (h == INVALID_HANDLE_VALUE) {
            if (first) {
                t.bytes = Result<std::uint64_t>::fail(path + L": " + win32ErrorMessage(GetLastError()));
                return t;
            }
            continue;  // An unreadable subfolder: skip it.
        }
        first = false;
        do {
            const std::wstring_view name = fd.cFileName;
            if (name == L"." || name == L"..") continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) stack.push_back(dir + L"\\" + fd.cFileName);
                continue;
            }
            bytes += (std::uint64_t{fd.nFileSizeHigh} << 32) | fd.nFileSizeLow;
            if (++t.files >= maxFiles || GetTickCount64() > deadline) {
                t.capped = true;
                break;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        if (t.capped) break;
    }
    t.bytes = bytes;
    return t;
}

std::wstring userTempFolder() {
    wchar_t buf[MAX_PATH + 1];
    const DWORD n = GetTempPathW(MAX_PATH + 1, buf);
    std::wstring p = n > 0 && n <= MAX_PATH ? std::wstring(buf, n) : std::wstring();
    while (!p.empty() && p.back() == L'\\') p.pop_back();
    return p;
}

std::wstring windowsTempFolder() { return windowsDirectory() + L"\\Temp"; }

}  // namespace pchc::platform
