#include "platform/file_read.h"

#include <algorithm>

#include "platform/win_error.h"

namespace pchc::platform {

Result<std::string> readFileBytes(const std::wstring& path, std::size_t maxBytes) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return Result<std::string>::fail(win32ErrorMessage(GetLastError()));
    struct Closer {
        HANDLE h;
        ~Closer() { CloseHandle(h); }
    } closer{file};

    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size)) return Result<std::string>::fail(win32ErrorMessage(GetLastError()));
    if (size.QuadPart < 0 || static_cast<unsigned long long>(size.QuadPart) > maxBytes)
        return Result<std::string>::fail(L"the file is larger than " + std::to_wstring(maxBytes / (1024 * 1024)) +
                                         L" MB, far bigger than any report");
    std::string data(static_cast<std::size_t>(size.QuadPart), '\0');
    std::size_t done = 0;
    while (done < data.size()) {
        const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(data.size() - done, 1u << 20));
        DWORD got = 0;
        if (!ReadFile(file, data.data() + done, chunk, &got, nullptr)) return Result<std::string>::fail(win32ErrorMessage(GetLastError()));
        if (got == 0) break;  // The file shrank while it was read.
        done += got;
    }
    data.resize(done);
    return data;
}

}  // namespace pchc::platform
