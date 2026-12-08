// Read-only registry access. Keys are only ever opened with KEY_READ; there is no write,
// create or delete API on purpose (the tool never changes the PC).
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/model.h"
#include "core/result.h"
#include "platform/handle.h"

namespace pchc::platform {

// Every RegKey error for a key or value that does not exist ends with this text, so callers
// can tell "not set" apart from "could not be read".
inline constexpr std::wstring_view kRegistryMissing = L"does not exist";
inline bool isRegistryMissing(std::wstring_view reason) { return reason.ends_with(kRegistryMissing); }

enum class RegHive { LocalMachine, CurrentUser, ClassesRoot, Users };

// Which registry view to read on 64-bit Windows. Wow64_64 (default) is the real 64-bit
// registry whatever the process bitness; Wow64_32 is the redirected 32-bit application view.
enum class RegView { Wow64_64, Wow64_32 };

struct RegRawValue {
    std::uint32_t type = 0;  // REG_* (see core/registry_data.h)
    std::vector<std::uint8_t> data;
};

class RegKey {
public:
    RegKey() = default;

    static Result<RegKey> open(RegHive hive, std::wstring_view subKey, RegView view = RegView::Wow64_64);
    Result<RegKey> openSubKey(std::wstring_view subKey) const;

    // Display path, e.g. "HKLM\SOFTWARE\Microsoft\Windows NT\CurrentVersion".
    const std::wstring& path() const { return path_; }

    // Value name L"" reads the key's default value.
    Result<RegRawValue> readRaw(std::wstring_view name) const;
    // Typed read through core::decodeRegValue (strings, DWORD/QWORD as int64, MULTI_SZ joined).
    Result<Value> read(std::wstring_view name) const;
    Result<std::wstring> readString(std::wstring_view name) const;   // REG_SZ / REG_EXPAND_SZ only
    Result<std::int64_t> readInteger(std::wstring_view name) const;  // REG_DWORD / REG_QWORD only
    Result<std::vector<std::wstring>> readMultiString(std::wstring_view name) const;

    Result<std::vector<std::wstring>> subKeyNames() const;
    Result<std::vector<std::wstring>> valueNames() const;

private:
    UniqueRegKey key_;
    std::wstring path_;
    REGSAM viewFlag_ = 0;
};

// One-shot conveniences: open, read one value, close.
Result<Value> readRegistryValue(RegHive hive, std::wstring_view subKey, std::wstring_view name,
                                RegView view = RegView::Wow64_64);
Result<std::wstring> readRegistryString(RegHive hive, std::wstring_view subKey, std::wstring_view name,
                                        RegView view = RegView::Wow64_64);
Result<std::int64_t> readRegistryInteger(RegHive hive, std::wstring_view subKey, std::wstring_view name,
                                         RegView view = RegView::Wow64_64);

}  // namespace pchc::platform
