#include "core/devices/device_info.h"

#include <cwchar>
#include <cwctype>

#include "core/devices/problem_codes.h"
#include "core/format.h"
#include "core/rules/facts.h"
#include "core/text.h"

namespace pchc::devices {
namespace {

constexpr const wchar_t* kSrcSetup = L"SetupAPI device properties";
constexpr const wchar_t* kSrcStatus = L"CM_Get_DevNode_Status";
constexpr const wchar_t* kSrcDriver = L"SetupAPI driver properties";
constexpr const wchar_t* kSrcSigned = L"Win32_PnPSignedDriver";
constexpr const wchar_t* kSrcNet = L"MSFT_NetAdapter";
constexpr const wchar_t* kSrcSpeeds = L"Driver's *SpeedDuplex setting options";

constexpr std::int64_t kMsPerDay = 86'400'000;
// 1995-01-01 UTC: no PnP driver is older, so earlier dates (0, 1601, 1970) are placeholders.
constexpr std::int64_t kEarliestPlausibleMs = 788'918'400'000;

void add(Component& c, const wchar_t* key, Value v, const wchar_t* unit, const wchar_t* source) {
    c.properties.push_back(Property{key, std::move(v), unit, source});
}

Value textOr(const std::wstring& s, const wchar_t* reasonWhenEmpty) {
    return s.empty() ? Value{Unavailable{reasonWhenEmpty}} : Value{s};
}

bool isBluetoothOwnerNamed(const std::wstring& enumerator) {
    return equalsNoCase(enumerator, L"BTHENUM") || equalsNoCase(enumerator, L"BTHLE") ||
           equalsNoCase(enumerator, L"BTHLEDEVICE");
}

bool isHex(wchar_t c) { return (c >= L'0' && c <= L'9') || (c >= L'a' && c <= L'f') || (c >= L'A' && c <= L'F'); }

const wchar_t* duplexText(NetworkSnapshot::Duplex d) {
    switch (d) {
        case NetworkSnapshot::Duplex::Half: return L"Half";
        case NetworkSnapshot::Duplex::Full: return L"Full";
        case NetworkSnapshot::Duplex::Unknown: break;
    }
    return L"Unknown";
}

// Speed named in an option's display text: "1.0 Gbps Full Duplex", "100 Mbps Half Duplex",
// "2,5 Gbps", "10Gbps". Only digits and a decimal point/comma are read, so localized words
// around them do not matter, but the unit must be Mbps or Gbps.
std::optional<std::uint64_t> speedFromText(const std::wstring& text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (!std::iswdigit(text[i])) continue;
        if (i > 0 && std::iswalnum(text[i - 1])) continue;  // Inside a word like "802.3u" or "Gb1".
        double whole = 0, frac = 0, scale = 0.1;
        std::size_t j = i;
        for (; j < text.size() && std::iswdigit(text[j]); ++j) whole = whole * 10 + (text[j] - L'0');
        if (j + 1 < text.size() && (text[j] == L'.' || text[j] == L',') && std::iswdigit(text[j + 1])) {
            for (++j; j < text.size() && std::iswdigit(text[j]); ++j, scale /= 10) frac += (text[j] - L'0') * scale;
        }
        while (j < text.size() && text[j] == L' ') ++j;
        const std::wstring rest = text.substr(j, 4);
        const auto starts = [&](const wchar_t* u) { return equalsNoCase(rest.substr(0, std::wcslen(u)), u); };
        const double v = whole + frac;
        if (starts(L"Gbps") || starts(L"Gb/s")) return static_cast<std::uint64_t>(v * 1000.0 + 0.5);
        if (starts(L"Mbps") || starts(L"Mb/s")) return static_cast<std::uint64_t>(v + 0.5);
    }
    return std::nullopt;
}

// The standardized numeric values of *SpeedDuplex (Microsoft, "Standardized INF Keywords for
// Ethernet"): 1/2 = 10 Mbps, 3/4 = 100 Mbps, 5/6 = 1 Gbps.
std::optional<std::uint64_t> speedFromStandardValue(const std::wstring& value) {
    const auto n = parseInt64(value);
    if (!n) return std::nullopt;
    switch (*n) {
        case 1:
        case 2: return 10;
        case 3:
        case 4: return 100;
        case 5:
        case 6: return 1000;
        default: return std::nullopt;
    }
}

void addNetwork(Component& c, const NetworkSnapshot& n) {
    add(c, rules::fact::kNetWired, Value{n.wired}, L"", kSrcNet);
    add(c, rules::fact::kNetConnected, Value{n.connected}, L"", kSrcNet);
    if (!n.connected) return;
    add(c, rules::fact::kNetLinkSpeedMbps,
        n.linkSpeedMbps ? Value{static_cast<std::int64_t>(*n.linkSpeedMbps)} : Value{Unavailable{n.linkSpeedMbps.error()}},
        L"Mbps", kSrcNet);
    add(c, rules::fact::kNetDuplex, Value{std::wstring(duplexText(n.duplex))}, L"", kSrcNet);
    if (n.speedForced) add(c, rules::fact::kNetSpeedForced, Value{*n.speedForced}, L"", kSrcSpeeds);
    if (n.wired)
        add(c, rules::fact::kNetMaxSpeedMbps,
            n.maxSpeedMbps ? Value{static_cast<std::int64_t>(*n.maxSpeedMbps)} : Value{Unavailable{n.maxSpeedMbps.error()}},
            L"Mbps", kSrcSpeeds);
}

}  // namespace

Category categoryForClass(const std::wstring& className) {
    struct Entry {
        const wchar_t* cls;
        Category category;
    };
    static constexpr Entry kMap[] = {
        {L"Display", Category::Graphics},   {L"Processor", Category::Processor}, {L"Battery", Category::Battery},
        {L"DiskDrive", Category::Storage},  {L"HDC", Category::Storage},         {L"SCSIAdapter", Category::Storage},
        {L"CDROM", Category::Storage},      {L"hdc", Category::Storage},
    };
    for (const Entry& e : kMap)
        if (equalsNoCase(className, e.cls)) return e.category;
    return Category::Configuration;
}

std::wstring deviceComponentId(const std::wstring& instanceId) {
    std::wstring lower = instanceId;
    for (wchar_t& ch : lower) ch = static_cast<wchar_t>(std::towlower(ch));
    std::uint64_t h = 0xcbf29ce484222325ull;  // FNV-1a 64 offset basis
    for (unsigned char ch : wideToUtf8(lower)) {
        h ^= ch;
        h *= 0x100000001b3ull;  // FNV prime
    }
    static constexpr wchar_t kDigits[] = L"0123456789abcdef";
    std::wstring id = L"devices/";
    for (int shift = 60; shift >= 0; shift -= 4) id.push_back(kDigits[(h >> shift) & 0xF]);
    return id;
}

std::wstring displayName(const DeviceSnapshot& d) {
    if (isBluetoothOwnerNamed(d.enumerator)) return L"Bluetooth device" + (d.className.empty() ? L"" : L" (" + d.className + L")");
    if (!d.name.empty()) return d.name;
    if (!d.className.empty()) return L"Unnamed " + d.className + L" device";
    return L"Unnamed device";
}

std::wstring maskHardwareId(const std::wstring& id) {
    std::wstring out = id;
    for (std::size_t at = 0; (at = out.find(L"DEV_", at)) != std::wstring::npos; at += 4) {
        const std::size_t start = at + 4;
        if (out.size() < start + 12) break;
        bool allHex = true;
        for (std::size_t i = 0; i < 12; ++i) allHex = allHex && isHex(out[start + i]);
        if (allHex && (out.size() == start + 12 || !isHex(out[start + 12])))
            for (std::size_t i = 6; i < 12; ++i) out[start + i] = L'X';
    }
    return out;
}

std::optional<std::int64_t> driverAgeDays(std::optional<std::int64_t> driverDateUnixMs, std::int64_t nowUnixMs) {
    if (!driverDateUnixMs || *driverDateUnixMs < kEarliestPlausibleMs || *driverDateUnixMs > nowUnixMs) return std::nullopt;
    return (nowUnixMs - *driverDateUnixMs) / kMsPerDay;
}

bool isInboxProvider(const std::wstring& provider) {
    return equalsNoCase(trim(provider), L"Microsoft") || equalsNoCase(trim(provider), L"Microsoft Corporation");
}

std::optional<std::uint64_t> maxSpeedFromOptions(const std::vector<std::pair<std::wstring, std::wstring>>& options) {
    std::optional<std::uint64_t> best;
    for (const auto& [value, text] : options) {
        if (trim(value) == L"0") continue;  // Auto negotiation names no speed.
        auto speed = speedFromText(text);
        if (!speed) speed = speedFromStandardValue(std::wstring(trim(value)));
        if (speed && (!best || *speed > *best)) best = speed;
    }
    return best;
}

Component deviceComponent(const DeviceSnapshot& d, std::int64_t nowUnixMs) {
    Component c;
    c.id = deviceComponentId(d.instanceId);
    c.category = categoryForClass(d.className);
    c.name = displayName(d);

    add(c, rules::fact::kDeviceClass, textOr(d.className, L"Windows reports no device class"), L"", kSrcSetup);
    add(c, L"device.manufacturer", textOr(d.manufacturer, L"Windows reports no manufacturer"), L"", kSrcSetup);
    if (!d.enumerator.empty()) add(c, rules::fact::kDeviceBus, Value{d.enumerator}, L"", kSrcSetup);
    add(c, L"device.hardware_id",
        d.hardwareIds.empty() ? Value{Unavailable{L"Windows reports no hardware id"}} : Value{maskHardwareId(d.hardwareIds.front())},
        L"", kSrcSetup);

    if (d.problemCode) {
        add(c, rules::fact::kDeviceProblemCode, Value{std::int64_t{*d.problemCode}}, L"", kSrcStatus);
        if (*d.problemCode != 0) {
            const ProblemInfo p = describeProblem(*d.problemCode);
            add(c, L"device.problem", Value{L"Code " + std::to_wstring(*d.problemCode) + L": " + p.name}, L"", kSrcStatus);
        }
    } else {
        add(c, rules::fact::kDeviceProblemCode, Value{Unavailable{d.problemCode.error()}}, L"", kSrcStatus);
    }

    const bool noDriver = d.problemCode && *d.problemCode == 28;
    const wchar_t* missing = noDriver ? L"No driver is installed for this device" : L"Windows reports no driver information";
    add(c, L"driver.provider", textOr(d.driverProvider, missing), L"", kSrcDriver);
    add(c, L"driver.version", textOr(d.driverVersion, missing), L"", kSrcDriver);
    if (d.driverDateUnixMs && *d.driverDateUnixMs >= kEarliestPlausibleMs)
        add(c, L"driver.date", Value{formatUtcDate(*d.driverDateUnixMs)}, L"", kSrcDriver);
    else
        add(c, L"driver.date", Value{Unavailable{d.driverDateUnixMs ? L"The driver reports no usable date" : missing}}, L"", kSrcDriver);
    add(c, L"driver.inf", textOr(d.infName, missing), L"", kSrcDriver);

    if (!d.driverProvider.empty() && !isInboxProvider(d.driverProvider))
        if (const auto age = driverAgeDays(d.driverDateUnixMs, nowUnixMs))
            add(c, rules::fact::kDriverAgeDays, Value{*age}, L"days", kSrcDriver);

    if (d.signature) {
        add(c, rules::fact::kDriverSigned, Value{d.signature->isSigned}, L"", kSrcSigned);
        if (!d.signature->signer.empty()) add(c, L"driver.signer", Value{d.signature->signer}, L"", kSrcSigned);
    }
    if (d.network) addNetwork(c, *d.network);
    return c;
}

NetworkSnapshot networkFromAdapter(const NetAdapterRow& row) {
    constexpr std::int64_t kMediumEthernet = 14;
    NetworkSnapshot n;
    n.wired = row.physicalMedium && *row.physicalMedium == kMediumEthernet && row.isVirtual && !*row.isVirtual;
    n.connected = row.mediaState && *row.mediaState == 1;
    if (!n.connected) {
        n.linkSpeedMbps = Result<std::uint64_t>::fail(L"The adapter is not connected");
        return n;
    }
    if (!row.speedBitsPerSecond)
        n.linkSpeedMbps = Result<std::uint64_t>::fail(row.speedBitsPerSecond.error());
    else if (*row.speedBitsPerSecond == 0)
        n.linkSpeedMbps = Result<std::uint64_t>::fail(L"Windows did not report a link speed");
    else
        n.linkSpeedMbps = (*row.speedBitsPerSecond + 500000) / 1000000;
    if (row.fullDuplex) n.duplex = *row.fullDuplex ? NetworkSnapshot::Duplex::Full : NetworkSnapshot::Duplex::Half;
    return n;
}

Component summaryComponent(const DeviceCounts& counts, const std::wstring& signatureError) {
    Component c;
    c.id = L"devices/summary";
    c.category = Category::Configuration;
    c.name = L"Devices and drivers";
    add(c, rules::fact::kDevicesTotal, Value{static_cast<std::int64_t>(counts.total)}, L"", kSrcSetup);
    add(c, rules::fact::kDevicesProblemCount, Value{static_cast<std::int64_t>(counts.problems)}, L"", kSrcStatus);
    add(c, rules::fact::kDevicesSignatureCheck,
        signatureError.empty() ? Value{std::wstring(L"Driver signatures read from Windows")} : Value{Unavailable{signatureError}}, L"",
        kSrcSigned);
    return c;
}

}  // namespace pchc::devices
