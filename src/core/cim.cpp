#include "core/cim.h"

#include "core/text.h"

namespace pchc {

std::int64_t daysFromCivil(int y, int m, int d) {
    // Howard Hinnant's days_from_civil.
    y -= m <= 2;
    const std::int64_t era = (y >= 0 ? y : y - 399) / 400;
    const auto yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153u * static_cast<unsigned>(m + (m > 2 ? -3 : 9)) + 2) / 5 + static_cast<unsigned>(d) - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<std::int64_t>(doe) - 719468;
}

std::optional<CimDateTime> parseCimDateTime(std::wstring_view s) {
    if (s.size() != 25 || s[14] != L'.') return std::nullopt;
    const wchar_t sign = s[21];
    if (sign != L'+' && sign != L'-') return std::nullopt;  // ':' marks an interval.
    auto field = [&](std::size_t pos, std::size_t len) { return parseUInt64(s.substr(pos, len)); };
    const auto year = field(0, 4), month = field(4, 2), day = field(6, 2), hour = field(8, 2),
               minute = field(10, 2), second = field(12, 2), micro = field(15, 6), offset = field(22, 3);
    if (!year || !month || !day || !hour || !minute || !second || !micro || !offset) return std::nullopt;
    if (*year < 1 || *month < 1 || *month > 12 || *day < 1 || *hour > 23 || *minute > 59 || *second > 59) return std::nullopt;
    const bool leap = (*year % 4 == 0 && *year % 100 != 0) || *year % 400 == 0;
    static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (*day > static_cast<std::uint64_t>(kDays[*month - 1] + ((*month == 2 && leap) ? 1 : 0))) return std::nullopt;

    const int offsetMinutes = static_cast<int>(*offset) * (sign == L'-' ? -1 : 1);
    const std::int64_t localSeconds =
        daysFromCivil(static_cast<int>(*year), static_cast<int>(*month), static_cast<int>(*day)) * 86400 +
        static_cast<std::int64_t>(*hour) * 3600 + static_cast<std::int64_t>(*minute) * 60 + static_cast<std::int64_t>(*second);
    CimDateTime out;
    out.utcOffsetMinutes = offsetMinutes;
    out.unixMs = (localSeconds - static_cast<std::int64_t>(offsetMinutes) * 60) * 1000 +
                 static_cast<std::int64_t>(*micro / 1000);
    return out;
}

std::optional<std::wstring> describeWbemError(std::uint32_t hr) {
    switch (hr) {
        case 0x80041001: return L"WMI call failed";
        case 0x80041002: return L"WMI object not found";
        case 0x80041003: return L"Access denied by WMI (administrator rights may be required)";
        case 0x80041004: return L"A WMI provider failed to supply the data";
        case 0x80041006: return L"WMI is out of memory";
        case 0x80041008: return L"Invalid WMI parameter";
        case 0x8004100A: return L"WMI transport failure";
        case 0x8004100C: return L"Not supported by this WMI provider";
        case 0x8004100E: return L"WMI namespace does not exist on this system";
        case 0x80041010: return L"WMI class does not exist on this system";
        case 0x80041011: return L"WMI provider is not registered";
        case 0x80041017: return L"Invalid WMI query";
        case 0x80041018: return L"Unsupported WMI query type";
        case 0x80041019: return L"This WMI query is not implemented by the provider";
        case 0x80041032: return L"WMI call was cancelled";
        case 0x80041033: return L"WMI service is shutting down";
        case 0x80041068: return L"WMI query is too complex";
        case 0x800706BA: return L"The WMI (RPC) service is unavailable";
        default: return std::nullopt;
    }
}

}  // namespace pchc
