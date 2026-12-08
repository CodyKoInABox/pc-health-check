#include "core/memory/pagefile.h"

#include <cwctype>

namespace pchc::memory {
namespace {

std::vector<std::wstring> splitSpaces(std::wstring_view s) {
    std::vector<std::wstring> out;
    std::wstring cur;
    for (wchar_t c : s) {
        if (std::iswspace(c)) {
            if (!cur.empty()) out.push_back(std::move(cur)), cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(std::move(cur));
    return out;
}

bool parseMB(const std::wstring& s, std::uint32_t& out) {
    if (s.empty() || s.size() > 9) return false;
    std::uint32_t v = 0;
    for (wchar_t c : s) {
        if (c < L'0' || c > L'9') return false;
        v = v * 10 + static_cast<std::uint32_t>(c - L'0');
    }
    out = v;
    return true;
}

}  // namespace

Result<std::vector<PageFileSetting>> parsePagingFiles(const std::vector<std::wstring>& entries) {
    std::vector<PageFileSetting> out;
    for (const std::wstring& e : entries) {
        const auto parts = splitSpaces(e);
        if (parts.empty()) continue;
        PageFileSetting s;
        s.path = parts[0];
        if (s.path.size() >= 2 && s.path[0] == L'?' && s.path[1] == L':') {
            s.sizing = PageFileSizing::AutomaticAllDrives;
        } else if (parts.size() == 1 || (parts.size() == 3 && parts[1] == L"0" && parts[2] == L"0")) {
            s.sizing = PageFileSizing::SystemManaged;
        } else if (parts.size() == 3 && parseMB(parts[1], s.initialMB) && parseMB(parts[2], s.maximumMB)) {
            s.sizing = PageFileSizing::Custom;
        } else {
            return Result<std::vector<PageFileSetting>>::fail(L"unrecognised paging file entry \"" + e + L"\"");
        }
        out.push_back(std::move(s));
    }
    return out;
}

std::wstring describeSetting(const PageFileSetting& s) {
    switch (s.sizing) {
        case PageFileSizing::AutomaticAllDrives: return L"Automatic (Windows manages all drives)";
        case PageFileSizing::SystemManaged: return s.path + L", system managed size";
        case PageFileSizing::Custom:
            return s.path + L", " + std::to_wstring(s.initialMB) + L"-" + std::to_wstring(s.maximumMB) + L" MB";
    }
    return s.path;
}

}  // namespace pchc::memory
