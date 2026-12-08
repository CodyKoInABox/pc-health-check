#include "platform/device_props.h"

#include <cstring>

#include "platform/win_error.h"

namespace pchc::platform::devprop {
namespace {

struct Raw {
    DEVPROPTYPE type = 0;
    std::vector<std::uint8_t> data;
};

std::optional<Result<Raw>> property(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    Raw raw;
    DWORD size = 0;
    if (!SetupDiGetDevicePropertyW(set, &dev, &key, &raw.type, nullptr, 0, &size, 0)) {
        const DWORD err = GetLastError();
        if (err == ERROR_NOT_FOUND) return std::nullopt;
        if (err != ERROR_INSUFFICIENT_BUFFER) return Result<Raw>::fail(win32ErrorMessage(err));
    }
    raw.data.resize(size);
    if (!SetupDiGetDevicePropertyW(set, &dev, &key, &raw.type, raw.data.data(), size, &size, 0))
        return Result<Raw>::fail(win32ErrorMessage(GetLastError()));
    raw.data.resize(size);
    return Result<Raw>(std::move(raw));
}

// NUL-separated strings (a single string is a list of one).
std::vector<std::wstring> splitList(const Raw& r) {
    std::wstring all(r.data.size() / sizeof(wchar_t), L'\0');
    if (!all.empty()) std::memcpy(all.data(), r.data.data(), all.size() * sizeof(wchar_t));
    std::vector<std::wstring> out;
    for (std::size_t pos = 0; pos < all.size();) {
        const std::size_t end = all.find(L'\0', pos);
        const std::size_t stop = end == std::wstring::npos ? all.size() : end;
        if (stop == pos) break;  // An empty string ends the list.
        out.push_back(all.substr(pos, stop - pos));
        pos = stop + 1;
    }
    return out;
}

}  // namespace

std::optional<Result<std::vector<std::wstring>>> stringList(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    using R = Result<std::vector<std::wstring>>;
    auto p = property(set, dev, key);
    if (!p) return std::nullopt;
    if (!*p) return R::fail(p->error());
    if ((*p)->type != DEVPROP_TYPE_STRING && (*p)->type != DEVPROP_TYPE_STRING_LIST) return R::fail(L"Unexpected property type");
    return R(splitList(**p));
}

std::optional<Result<std::wstring>> string(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    auto list = stringList(set, dev, key);
    if (!list) return std::nullopt;
    if (!*list) return Result<std::wstring>::fail(list->error());
    return Result<std::wstring>((*list)->empty() ? std::wstring() : (*list)->front());
}

std::optional<Result<std::uint32_t>> uint32(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    auto p = property(set, dev, key);
    if (!p) return std::nullopt;
    if (!*p) return Result<std::uint32_t>::fail(p->error());
    if ((*p)->type != DEVPROP_TYPE_UINT32 || (*p)->data.size() != 4) return Result<std::uint32_t>::fail(L"Unexpected property type");
    std::uint32_t v = 0;
    std::memcpy(&v, (*p)->data.data(), 4);
    return Result<std::uint32_t>(v);
}

std::optional<Result<std::int64_t>> fileTimeUnixMs(HDEVINFO set, SP_DEVINFO_DATA& dev, const DEVPROPKEY& key) {
    auto p = property(set, dev, key);
    if (!p) return std::nullopt;
    if (!*p) return Result<std::int64_t>::fail(p->error());
    if ((*p)->type != DEVPROP_TYPE_FILETIME || (*p)->data.size() != 8) return Result<std::int64_t>::fail(L"Unexpected property type");
    std::uint64_t ticks = 0;
    std::memcpy(&ticks, (*p)->data.data(), 8);
    constexpr std::uint64_t kUnixEpochTicks = 116444736000000000ull;
    if (ticks < kUnixEpochTicks) return Result<std::int64_t>::fail(L"The date is before 1970");
    return Result<std::int64_t>(static_cast<std::int64_t>((ticks - kUnixEpochTicks) / 10000));
}

}  // namespace pchc::platform::devprop
