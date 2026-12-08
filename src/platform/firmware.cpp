#include "platform/firmware.h"

#include "platform/win_error.h"

namespace pchc::platform {
namespace {

std::wstring providerName(DWORD p) {
    std::wstring s;
    for (int shift = 24; shift >= 0; shift -= 8) s.push_back(static_cast<wchar_t>((p >> shift) & 0xFF));
    return s;
}

}  // namespace

Result<std::vector<std::uint8_t>> readFirmwareTable(DWORD provider, DWORD tableId) {
    using Out = Result<std::vector<std::uint8_t>>;
    const std::wstring what = L"Firmware table " + providerName(provider);
    std::vector<std::uint8_t> buffer;
    UINT size = GetSystemFirmwareTable(provider, tableId, nullptr, 0);
    // The table can grow between the size query and the read: retry with the new size.
    for (int attempt = 0; attempt < 4; ++attempt) {
        if (size == 0) return Out::fail(what + L": " + win32ErrorMessage(GetLastError()));
        buffer.resize(size);
        const UINT written = GetSystemFirmwareTable(provider, tableId, buffer.data(), size);
        if (written == 0) return Out::fail(what + L": " + win32ErrorMessage(GetLastError()));
        if (written <= size) {
            buffer.resize(written);
            return buffer;
        }
        size = written;
    }
    return Out::fail(what + L": table size kept changing while it was read");
}

Result<std::vector<DWORD>> enumFirmwareTables(DWORD provider) {
    using Out = Result<std::vector<DWORD>>;
    const UINT bytes = EnumSystemFirmwareTables(provider, nullptr, 0);
    if (bytes == 0) return Out::fail(L"Firmware table list " + providerName(provider) + L": " + win32ErrorMessage(GetLastError()));
    std::vector<DWORD> ids(bytes / sizeof(DWORD) + 1);
    const UINT written = EnumSystemFirmwareTables(provider, ids.data(), static_cast<DWORD>(ids.size() * sizeof(DWORD)));
    if (written == 0) return Out::fail(L"Firmware table list " + providerName(provider) + L": " + win32ErrorMessage(GetLastError()));
    ids.resize(written / sizeof(DWORD));
    return ids;
}

Result<SmbiosTable> readSmbios() {
    auto raw = readFirmwareTable(kProviderSmbios, 0);
    if (!raw) return Result<SmbiosTable>::fail(L"SMBIOS unavailable. " + raw.error());
    auto table = parseRawSmbiosData(raw.value());
    if (!table) return Result<SmbiosTable>::fail(L"SMBIOS data was returned but is too short to contain a header");
    return std::move(*table);
}

Result<FirmwareType> firmwareType() {
    // GetFirmwareType exists on Windows 8 and later; resolve it at run time anyway so a
    // missing export is "unavailable", not a failure to start.
    using Fn = BOOL(WINAPI*)(FIRMWARE_TYPE*);
    const HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
    const auto fn = kernel ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(kernel, "GetFirmwareType"))) : nullptr;
    if (!fn) return Result<FirmwareType>::fail(L"GetFirmwareType is not available on this Windows version");
    FIRMWARE_TYPE type = FirmwareTypeUnknown;
    if (!fn(&type)) return Result<FirmwareType>::fail(L"GetFirmwareType: " + win32ErrorMessage(GetLastError()));
    switch (type) {
        case FirmwareTypeBios: return FirmwareType::Bios;
        case FirmwareTypeUefi: return FirmwareType::Uefi;
        default: return FirmwareType::Unknown;
    }
}

}  // namespace pchc::platform
