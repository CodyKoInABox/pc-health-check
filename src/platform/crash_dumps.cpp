#include "platform/crash_dumps.h"

#include <array>

#include "core/events/dump_header.h"
#include "platform/handle.h"
#include "platform/registry.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

std::int64_t unixMsFromFileTime(const FILETIME& ft) {
    const std::uint64_t ticks = (std::uint64_t{ft.dwHighDateTime} << 32) | ft.dwLowDateTime;
    constexpr std::uint64_t kEpochDelta = 116444736000000000ull;  // 1601 -> 1970 in 100 ns.
    return static_cast<std::int64_t>((ticks - kEpochDelta) / 10000);
}

std::wstring expand(const std::wstring& s) {
    const DWORD n = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (n == 0) return s;
    std::wstring out(n, L'\0');
    if (ExpandEnvironmentStringsW(s.c_str(), out.data(), n) == 0) return s;
    out.resize(n - 1);
    return out;
}

std::wstring windowsDir() {
    wchar_t buf[MAX_PATH];
    const UINT n = GetSystemWindowsDirectoryW(buf, MAX_PATH);
    return n > 0 && n < MAX_PATH ? std::wstring(buf, n) : std::wstring(L"C:\\Windows");
}

bool absent(DWORD err) { return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND; }

void readHeader(events::DumpFile& f) {
    UniqueHandle h(CreateFileW(f.path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                               nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!h) {
        f.headerNote = L"Could not open the file: " + win32ErrorMessage(GetLastError());
        return;
    }
    std::array<std::uint8_t, events::kDumpHeaderBytes> bytes{};
    DWORD read = 0;
    if (!ReadFile(h.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr)) {
        f.headerNote = L"Could not read the file: " + win32ErrorMessage(GetLastError());
        return;
    }
    const auto header = events::parseDumpHeader(std::span<const std::uint8_t>(bytes.data(), read));
    if (header) f.bugcheckCode = header->bugcheckCode;
    else f.headerNote = header.error();
}

}  // namespace

DumpLocations dumpLocations() {
    constexpr const wchar_t* kKey = L"SYSTEM\\CurrentControlSet\\Control\\CrashControl";
    DumpLocations l{windowsDir() + L"\\Minidump", windowsDir() + L"\\MEMORY.DMP"};
    if (auto v = readRegistryString(RegHive::LocalMachine, kKey, L"MinidumpDir"); v && !v->empty()) l.minidumpDir = expand(*v);
    if (auto v = readRegistryString(RegHive::LocalMachine, kKey, L"DumpFile"); v && !v->empty()) l.memoryDump = expand(*v);
    return l;
}

events::DumpScan scanDumpFolder(const std::wstring& folder) {
    events::DumpScan scan;
    scan.location = folder;
    WIN32_FIND_DATAW fd{};
    const std::wstring pattern = folder + L"\\*.dmp";
    HANDLE find = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 0);
    if (find == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        if (!absent(err)) scan.error = win32ErrorMessage(err);
        return scan;
    }
    constexpr std::size_t kMaxFiles = 200;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        events::DumpFile f;
        f.path = folder + L"\\" + fd.cFileName;
        f.modifiedUnixMs = unixMsFromFileTime(fd.ftLastWriteTime);
        f.sizeBytes = (std::uint64_t{fd.nFileSizeHigh} << 32) | fd.nFileSizeLow;
        readHeader(f);
        scan.files.push_back(std::move(f));
    } while (scan.files.size() < kMaxFiles && FindNextFileW(find, &fd));
    FindClose(find);
    return scan;
}

events::DumpScan scanDumpFile(const std::wstring& path) {
    events::DumpScan scan;
    scan.location = path;
    WIN32_FILE_ATTRIBUTE_DATA fa{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fa)) {
        const DWORD err = GetLastError();
        if (!absent(err)) scan.error = win32ErrorMessage(err);
        return scan;
    }
    events::DumpFile f;
    f.path = path;
    f.modifiedUnixMs = unixMsFromFileTime(fa.ftLastWriteTime);
    f.sizeBytes = (std::uint64_t{fa.nFileSizeHigh} << 32) | fa.nFileSizeLow;
    readHeader(f);
    scan.files.push_back(std::move(f));
    return scan;
}

}  // namespace pchc::platform
