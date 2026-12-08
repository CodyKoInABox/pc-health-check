#include "platform/registry.h"

#include "core/registry_data.h"
#include "core/text.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

constexpr std::size_t kMaxValueBytes = 64u * 1024 * 1024;  // Sanity cap against hostile/corrupt hives.

HKEY hiveKey(RegHive h) {
    switch (h) {
        case RegHive::LocalMachine: return HKEY_LOCAL_MACHINE;
        case RegHive::CurrentUser: return HKEY_CURRENT_USER;
        case RegHive::ClassesRoot: return HKEY_CLASSES_ROOT;
        case RegHive::Users: return HKEY_USERS;
    }
    return HKEY_LOCAL_MACHINE;
}

const wchar_t* hiveName(RegHive h) {
    switch (h) {
        case RegHive::LocalMachine: return L"HKLM";
        case RegHive::CurrentUser: return L"HKCU";
        case RegHive::ClassesRoot: return L"HKCR";
        case RegHive::Users: return L"HKU";
    }
    return L"HKLM";
}

std::wstring statusMessage(LONG status) {
    if (status == ERROR_FILE_NOT_FOUND) return std::wstring(kRegistryMissing);
    return win32ErrorMessage(static_cast<DWORD>(status));
}

std::wstring joinPath(const std::wstring& base, std::wstring_view sub) {
    if (sub.empty()) return base;
    return base + L"\\" + std::wstring(sub);
}

}  // namespace

Result<RegKey> RegKey::open(RegHive hive, std::wstring_view subKey, RegView view) {
    RegKey k;
    k.viewFlag_ = view == RegView::Wow64_64 ? KEY_WOW64_64KEY : KEY_WOW64_32KEY;
    k.path_ = joinPath(hiveName(hive), subKey);
    const std::wstring sub(subKey);
    const LONG status = RegOpenKeyExW(hiveKey(hive), sub.c_str(), 0, KEY_READ | k.viewFlag_, k.key_.put());
    if (status != ERROR_SUCCESS)
        return Result<RegKey>::fail(L"Registry key " + k.path_ + L": " + statusMessage(status));
    return k;
}

Result<RegKey> RegKey::openSubKey(std::wstring_view subKey) const {
    RegKey k;
    k.viewFlag_ = viewFlag_;
    k.path_ = joinPath(path_, subKey);
    const std::wstring sub(subKey);
    const LONG status = RegOpenKeyExW(key_.get(), sub.c_str(), 0, KEY_READ | viewFlag_, k.key_.put());
    if (status != ERROR_SUCCESS)
        return Result<RegKey>::fail(L"Registry key " + k.path_ + L": " + statusMessage(status));
    return k;
}

Result<RegRawValue> RegKey::readRaw(std::wstring_view name) const {
    const std::wstring valueName(name);
    const std::wstring where = L"Registry value " + joinPath(path_, name.empty() ? L"(Default)" : name);
    RegRawValue out;
    DWORD size = 0;
    // The value can change between the size query and the read, so retry a few times.
    for (int attempt = 0; attempt < 8; ++attempt) {
        DWORD type = 0;
        out.data.resize(size);
        DWORD capacity = size;
        const LONG status = RegQueryValueExW(key_.get(), valueName.c_str(), nullptr, &type,
                                             out.data.empty() ? nullptr : out.data.data(), &capacity);
        if (status == ERROR_SUCCESS) {
            if (capacity > out.data.size() && !out.data.empty())  // Cannot happen; stay defensive.
                return Result<RegRawValue>::fail(where + L": inconsistent size from the registry");
            if (out.data.empty() && capacity != 0) {  // We only asked for the size.
                size = capacity;
                continue;
            }
            out.data.resize(capacity);
            out.type = type;
            return out;
        }
        if (status != ERROR_MORE_DATA) return Result<RegRawValue>::fail(where + L": " + statusMessage(status));
        if (capacity > kMaxValueBytes) return Result<RegRawValue>::fail(where + L": value is unreasonably large");
        size = capacity > size ? capacity : size * 2 + 16;
    }
    return Result<RegRawValue>::fail(where + L": value kept changing while it was read");
}

Result<Value> RegKey::read(std::wstring_view name) const {
    auto raw = readRaw(name);
    if (!raw) return Result<Value>::fail(raw.error());
    return decodeRegValue(raw->type, raw->data).withContext(L"Registry value " + joinPath(path_, name));
}

Result<std::wstring> RegKey::readString(std::wstring_view name) const {
    auto raw = readRaw(name);
    if (!raw) return Result<std::wstring>::fail(raw.error());
    if (raw->type != kRegSz && raw->type != kRegExpandSz)
        return Result<std::wstring>::fail(L"Registry value " + joinPath(path_, name) + L" is " +
                                          std::wstring(regTypeName(raw->type)) + L", expected a string");
    return decodeRegString(raw->data);
}

Result<std::int64_t> RegKey::readInteger(std::wstring_view name) const {
    auto raw = readRaw(name);
    if (!raw) return Result<std::int64_t>::fail(raw.error());
    if (raw->type != kRegDword && raw->type != kRegQword)
        return Result<std::int64_t>::fail(L"Registry value " + joinPath(path_, name) + L" is " +
                                          std::wstring(regTypeName(raw->type)) + L", expected a number");
    auto v = decodeRegValue(raw->type, raw->data);
    if (!v) return Result<std::int64_t>::fail(v.error());
    if (const auto* i = std::get_if<std::int64_t>(&v.value())) return *i;
    return Result<std::int64_t>::fail(L"Registry value " + joinPath(path_, name) + L" does not fit in 63 bits");
}

Result<std::vector<std::wstring>> RegKey::readMultiString(std::wstring_view name) const {
    auto raw = readRaw(name);
    if (!raw) return Result<std::vector<std::wstring>>::fail(raw.error());
    if (raw->type != kRegMultiSz)
        return Result<std::vector<std::wstring>>::fail(L"Registry value " + joinPath(path_, name) + L" is " +
                                                       std::wstring(regTypeName(raw->type)) + L", expected REG_MULTI_SZ");
    return decodeRegMultiString(raw->data);
}

Result<std::vector<std::wstring>> RegKey::subKeyNames() const {
    DWORD count = 0, maxLen = 0;
    LONG status = RegQueryInfoKeyW(key_.get(), nullptr, nullptr, nullptr, &count, &maxLen, nullptr, nullptr, nullptr,
                                   nullptr, nullptr, nullptr);
    if (status != ERROR_SUCCESS)
        return Result<std::vector<std::wstring>>::fail(L"Registry key " + path_ + L": " + statusMessage(status));
    std::vector<std::wstring> names;
    std::wstring buffer(static_cast<std::size_t>(maxLen) + 1, L'\0');
    for (DWORD i = 0;; ++i) {
        DWORD len = static_cast<DWORD>(buffer.size());
        status = RegEnumKeyExW(key_.get(), i, buffer.data(), &len, nullptr, nullptr, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (status == ERROR_MORE_DATA) {  // A subkey was added after the size query.
            buffer.resize(buffer.size() * 2);
            --i;
            continue;
        }
        if (status != ERROR_SUCCESS)
            return Result<std::vector<std::wstring>>::fail(L"Registry key " + path_ + L": " + statusMessage(status));
        names.emplace_back(buffer.data(), len);
    }
    return names;
}

Result<std::vector<std::wstring>> RegKey::valueNames() const {
    DWORD count = 0, maxLen = 0;
    LONG status = RegQueryInfoKeyW(key_.get(), nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &count, &maxLen,
                                   nullptr, nullptr, nullptr);
    if (status != ERROR_SUCCESS)
        return Result<std::vector<std::wstring>>::fail(L"Registry key " + path_ + L": " + statusMessage(status));
    std::vector<std::wstring> names;
    std::wstring buffer(static_cast<std::size_t>(maxLen) + 1, L'\0');
    for (DWORD i = 0;; ++i) {
        DWORD len = static_cast<DWORD>(buffer.size());
        status = RegEnumValueW(key_.get(), i, buffer.data(), &len, nullptr, nullptr, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS) break;
        if (status == ERROR_MORE_DATA) {
            buffer.resize(buffer.size() * 2);
            --i;
            continue;
        }
        if (status != ERROR_SUCCESS)
            return Result<std::vector<std::wstring>>::fail(L"Registry key " + path_ + L": " + statusMessage(status));
        names.emplace_back(buffer.data(), len);
    }
    return names;
}

Result<Value> readRegistryValue(RegHive hive, std::wstring_view subKey, std::wstring_view name, RegView view) {
    auto key = RegKey::open(hive, subKey, view);
    if (!key) return Result<Value>::fail(key.error());
    return key->read(name);
}

Result<std::wstring> readRegistryString(RegHive hive, std::wstring_view subKey, std::wstring_view name, RegView view) {
    auto key = RegKey::open(hive, subKey, view);
    if (!key) return Result<std::wstring>::fail(key.error());
    return key->readString(name);
}

Result<std::int64_t> readRegistryInteger(RegHive hive, std::wstring_view subKey, std::wstring_view name,
                                         RegView view) {
    auto key = RegKey::open(hive, subKey, view);
    if (!key) return Result<std::int64_t>::fail(key.error());
    return key->readInteger(name);
}

}  // namespace pchc::platform
