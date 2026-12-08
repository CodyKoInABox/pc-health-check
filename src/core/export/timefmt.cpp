#include "core/export/timefmt.h"

#include <cstdio>

namespace pchc::exporting {
namespace {

std::int64_t floorDiv(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
    return q;
}

std::wstring sanitizeForFileName(std::wstring_view name) {
    std::wstring out;
    for (wchar_t c : name) {
        const bool ok = (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') ||
                        c == L'-' || c == L'_' || c == L'.' || c == L' ' || c > 0x7F;
        // Keep non-ASCII letters (computer names may contain them) but drop anything that is a
        // control character or illegal in a Windows path, and collapse the rest to '-'.
        if (c < 0x20 || c == 0x7F) continue;
        out.push_back(ok ? c : L'-');
    }
    // Windows strips trailing dots/spaces; leading ones only look odd. (The final name always
    // starts with a fixed prefix, so reserved device names like CON cannot occur.)
    while (!out.empty() && (out.back() == L'.' || out.back() == L' ')) out.pop_back();
    std::size_t lead = 0;
    while (lead < out.size() && (out[lead] == L'.' || out[lead] == L' ')) ++lead;
    out.erase(0, lead);
    if (out.size() > 40) out.resize(40);
    return out;
}

}  // namespace

CivilTime civilFromUnixMs(std::int64_t unixMs) {
    const std::int64_t secs = floorDiv(unixMs, 1000);
    const std::int64_t days = floorDiv(secs, 86400);
    const auto secOfDay = static_cast<int>(secs - days * 86400);

    // Howard Hinnant's civil_from_days.
    const std::int64_t z = days + 719468;
    const std::int64_t era = floorDiv(z, 146097);
    const auto doe = static_cast<unsigned>(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const std::int64_t y = static_cast<std::int64_t>(yoe) + era * 400;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    const unsigned d = doy - (153 * mp + 2) / 5 + 1;
    const unsigned m = mp < 10 ? mp + 3 : mp - 9;

    CivilTime t;
    t.year = static_cast<int>(y + (m <= 2 ? 1 : 0));
    t.month = static_cast<int>(m);
    t.day = static_cast<int>(d);
    t.hour = secOfDay / 3600;
    t.minute = secOfDay % 3600 / 60;
    t.second = secOfDay % 60;
    return t;
}

std::string formatIsoUtc(std::int64_t unixMs) {
    const CivilTime t = civilFromUnixMs(unixMs);
    const int ms = static_cast<int>(unixMs - floorDiv(unixMs, 1000) * 1000);
    char buf[48];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", t.year, t.month, t.day, t.hour, t.minute,
                  t.second, ms);
    return buf;
}

std::string formatDisplayUtc(std::int64_t unixMs) {
    const CivilTime t = civilFromUnixMs(unixMs);
    char buf[48];
    std::snprintf(buf, sizeof buf, "%04d-%02d-%02d %02d:%02d:%02d UTC", t.year, t.month, t.day, t.hour, t.minute,
                  t.second);
    return buf;
}

std::wstring suggestedFileName(std::wstring_view machineName, const CivilTime& t, std::wstring_view ext) {
    char stamp[24];
    std::snprintf(stamp, sizeof stamp, "%04d%02d%02d-%02d%02d%02d", t.year, t.month, t.day, t.hour, t.minute, t.second);
    std::wstring name = L"PC-Health-Check_";
    const std::wstring machine = sanitizeForFileName(machineName);
    if (!machine.empty()) name += machine + L"_";
    for (const char* p = stamp; *p; ++p) name.push_back(static_cast<wchar_t>(*p));
    name += L".";
    name += ext;
    return name;
}

}  // namespace pchc::exporting
