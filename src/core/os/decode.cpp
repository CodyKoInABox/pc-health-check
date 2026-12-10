#include "core/os/decode.h"

#include <cwctype>

#include "core/cim.h"
#include "core/text.h"

namespace pchc::os {

namespace {

bool containsNoCase(std::wstring_view haystack, std::wstring_view needle) {
    if (needle.empty() || haystack.size() < needle.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i)
        if (equalsNoCase(haystack.substr(i, needle.size()), needle)) return true;
    return false;
}

}  // namespace

bool isDefenderUpdate(std::wstring_view title) {
    // KB2267602 (definitions), KB915597 (their old name) and KB4052623 (the antimalware platform)
    // never change; the English words cover titles of other Defender packages.
    static constexpr std::wstring_view kNeedles[] = {L"KB2267602", L"KB4052623", L"KB915597", L"Security Intelligence Update for",
                                                     L"Microsoft Defender", L"Windows Defender"};
    for (const std::wstring_view needle : kNeedles)
        if (containsNoCase(title, needle)) return true;
    return false;
}

AvState decodeAvProductState(std::uint32_t s) {
    const std::uint32_t scanner = (s >> 12) & 0xF;
    const std::uint32_t definitions = (s >> 4) & 0xF;
    return {scanner == 1, definitions == 0};
}

UacLevel decodeUac(std::optional<std::int64_t> enableLua, std::optional<std::int64_t> consent,
                   std::optional<std::int64_t> secureDesktop) {
    UacLevel u;
    u.enabled = enableLua.value_or(1) != 0;
    const std::int64_t c = consent.value_or(5);
    const bool dim = secureDesktop.value_or(1) != 0;
    u.prompts = u.enabled && c != 0;
    if (!u.enabled) u.description = L"Off (User Account Control is disabled)";
    else if (c == 0) u.description = L"Never notify (administrators are elevated without a prompt)";
    else if (c == 2 && dim) u.description = L"Always notify";
    else if (c == 5 && dim) u.description = L"Notify only when apps make changes (default)";
    else if (c == 5) u.description = L"Notify only when apps make changes (do not dim the desktop)";
    else u.description = L"Custom (ConsentPromptBehaviorAdmin = " + std::to_wstring(c) + L")";
    return u;
}

std::wstring licenseStatusName(std::int64_t s) {
    switch (s) {
        case 0: return L"Unlicensed";
        case 1: return L"Licensed (activated)";
        case 2: return L"Initial grace period";
        case 3: return L"Additional grace period (hardware changed)";
        case 4: return L"Non-genuine grace period";
        case 5: return L"Notification mode (not activated)";
        case 6: return L"Extended grace period";
        default: return L"Unknown (" + std::to_wstring(s) + L")";
    }
}

std::wstring bitLockerShellStatusName(std::int64_t v) {
    switch (v) {
        case 1: return L"On";
        case 2: return L"Off";
        case 3: return L"Encrypting";
        case 4: return L"Decrypting";
        case 5: return L"Suspended";
        case 6: return L"On (locked)";
        case 7: return L"Off (not available for this drive)";
        case 8: return L"Waiting for activation";
        default: return L"Unknown (" + std::to_wstring(v) + L")";
    }
}

std::wstring bitLockerProtectionStatusName(std::int64_t v) {
    switch (v) {
        case 0: return L"Off";
        case 1: return L"On";
        case 2: return L"Unknown (drive locked)";
        default: return L"Unknown (" + std::to_wstring(v) + L")";
    }
}

bool deviceGuardHasService(std::wstring_view list, int service) {
    std::size_t pos = 0;
    while (pos <= list.size()) {
        std::size_t end = list.find(L';', pos);
        if (end == std::wstring_view::npos) end = list.size();
        if (const auto v = parseInt64(trim(list.substr(pos, end - pos))); v && *v == service) return true;
        pos = end + 1;
    }
    return false;
}

std::wstring vbsStatusName(std::int64_t v) {
    switch (v) {
        case 0: return L"Off";
        case 1: return L"Enabled but not running";
        case 2: return L"Running";
        default: return L"Unknown (" + std::to_wstring(v) + L")";
    }
}

std::wstring optionalFeatureStateName(std::int64_t v) {
    switch (v) {
        case 1: return L"Enabled";
        case 2: return L"Disabled";
        case 3: return L"Not present";
        default: return L"Unknown (" + std::to_wstring(v) + L")";
    }
}

std::optional<std::int64_t> parseHotfixDate(std::wstring_view text) {
    const std::wstring_view t = trim(text);
    auto valid = [](std::int64_t y, std::int64_t m, std::int64_t d) -> std::optional<std::int64_t> {
        if (y < 1990 || y > 2200 || m < 1 || m > 12 || d < 1 || d > 31) return std::nullopt;
        return daysFromCivil(static_cast<int>(y), static_cast<int>(m), static_cast<int>(d));
    };
    if (const auto s1 = t.find(L'/'); s1 != std::wstring_view::npos) {
        const auto s2 = t.find(L'/', s1 + 1);
        if (s2 == std::wstring_view::npos) return std::nullopt;
        const auto m = parseInt64(t.substr(0, s1)), d = parseInt64(t.substr(s1 + 1, s2 - s1 - 1)),
                   y = parseInt64(t.substr(s2 + 1));
        if (!m || !d || !y) return std::nullopt;
        return valid(*y, *m, *d);
    }
    if (t.size() == 8) {
        const auto v = parseInt64(t);
        if (!v) return std::nullopt;
        return valid(*v / 10000, *v / 100 % 100, *v % 100);
    }
    if (t.size() == 16) {  // FILETIME in hex
        std::uint64_t ticks = 0;
        for (wchar_t ch : t) {
            if (!std::iswxdigit(ch)) return std::nullopt;
            ticks = ticks * 16 + static_cast<std::uint64_t>(std::iswdigit(ch) ? ch - L'0' : (std::towlower(ch) - L'a' + 10));
        }
        constexpr std::uint64_t kEpoch = 116444736000000000ull, kTicksPerDay = 864000000000ull;
        if (ticks < kEpoch) return std::nullopt;
        return static_cast<std::int64_t>((ticks - kEpoch) / kTicksPerDay);
    }
    return std::nullopt;
}

}  // namespace pchc::os
