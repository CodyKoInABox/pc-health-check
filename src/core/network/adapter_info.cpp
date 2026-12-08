#include "core/network/adapter_info.h"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "core/text.h"

namespace pchc::network {
namespace {

std::wstring lower(std::wstring_view s) {
    std::wstring out(s);
    for (wchar_t& c : out)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return out;
}

std::optional<std::array<std::uint8_t, 4>> parseV4(std::wstring_view s) {
    std::array<std::uint8_t, 4> out{};
    std::size_t part = 0;
    int digits = 0;
    unsigned value = 0;
    for (std::size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == L'.') {
            if (digits == 0 || part >= 4 || value > 255) return std::nullopt;
            out[part++] = static_cast<std::uint8_t>(value);
            digits = 0;
            value = 0;
        } else if (s[i] >= L'0' && s[i] <= L'9') {
            value = value * 10 + static_cast<unsigned>(s[i] - L'0');
            if (++digits > 3) return std::nullopt;
        } else {
            return std::nullopt;
        }
    }
    if (part != 4) return std::nullopt;
    return out;
}

// Eight 16-bit groups; handles "::" and drops a "%scope" suffix. IPv4-in-IPv6 text is not accepted.
std::optional<std::array<std::uint16_t, 8>> parseV6(std::wstring_view s) {
    if (const std::size_t pct = s.find(L'%'); pct != std::wstring_view::npos) s = s.substr(0, pct);
    if (s.empty() || s.find(L'.') != std::wstring_view::npos) return std::nullopt;
    const std::size_t gap = s.find(L"::");
    if (gap != std::wstring_view::npos && s.find(L"::", gap + 1) != std::wstring_view::npos) return std::nullopt;
    const auto groups = [](std::wstring_view part) -> std::optional<std::vector<std::uint16_t>> {
        std::vector<std::uint16_t> out;
        if (part.empty()) return out;
        std::size_t start = 0;
        for (std::size_t i = 0; i <= part.size(); ++i) {
            if (i == part.size() || part[i] == L':') {
                const std::wstring_view g = part.substr(start, i - start);
                if (g.empty() || g.size() > 4) return std::nullopt;
                unsigned v = 0;
                for (wchar_t c : g) {
                    unsigned d;
                    if (c >= L'0' && c <= L'9') d = static_cast<unsigned>(c - L'0');
                    else if (c >= L'a' && c <= L'f') d = static_cast<unsigned>(c - L'a' + 10);
                    else if (c >= L'A' && c <= L'F') d = static_cast<unsigned>(c - L'A' + 10);
                    else return std::nullopt;
                    v = v * 16 + d;
                }
                out.push_back(static_cast<std::uint16_t>(v));
                start = i + 1;
            }
        }
        return out;
    };
    std::vector<std::uint16_t> head, tail;
    if (gap == std::wstring_view::npos) {
        const auto all = groups(s);
        if (!all || all->size() != 8) return std::nullopt;
        head = *all;
    } else {
        const auto h = groups(s.substr(0, gap)), t = groups(s.substr(gap + 2));
        if (!h || !t || h->size() + t->size() > 7) return std::nullopt;
        head = *h;
        tail = *t;
    }
    std::array<std::uint16_t, 8> out{};
    for (std::size_t i = 0; i < head.size(); ++i) out[i] = head[i];
    for (std::size_t i = 0; i < tail.size(); ++i) out[8 - tail.size() + i] = tail[i];
    return out;
}

double pct(std::uint64_t part, std::uint64_t whole) { return static_cast<double>(part) * 100.0 / static_cast<double>(whole); }

}  // namespace

std::wstring_view adapterKindName(AdapterKind k) {
    switch (k) {
        case AdapterKind::Ethernet: return L"Ethernet";
        case AdapterKind::WiFi: return L"Wi-Fi";
        case AdapterKind::Other: break;
    }
    return L"Other";
}

std::wstring_view mediaStateName(MediaState s) {
    switch (s) {
        case MediaState::Connected: return L"Connected";
        case MediaState::Disconnected: return L"Disconnected";
        case MediaState::Unknown: break;
    }
    return L"Unknown";
}

Rates rates(const Counters& c) {
    Rates r;
    const std::uint64_t inDelivered = c.inUcastPkts + c.inNUcastPkts, outRequested = c.outUcastPkts + c.outNUcastPkts;
    r.packets = inDelivered + outRequested;
    r.errors = c.inErrors + c.outErrors;
    r.discards = c.inDiscards + c.outDiscards;
    const std::uint64_t offered = inDelivered + c.inErrors + c.inDiscards + outRequested;
    if (offered != 0) {
        r.errorPct = pct(r.errors, offered);
        r.discardPct = pct(r.discards, offered);
    }
    return r;
}

std::wstring normalizeGuid(std::wstring_view guid) {
    guid = trim(guid);
    if (!guid.empty() && guid.front() == L'{') guid.remove_prefix(1);
    if (!guid.empty() && guid.back() == L'}') guid.remove_suffix(1);
    return lower(guid);
}

std::wstring maskSsid(const std::vector<std::uint8_t>& ssid) {
    if (ssid.empty()) return L"(hidden network)";
    std::string bytes(ssid.begin(), ssid.end());
    const std::wstring wide = utf8ToWide(bytes);
    if (wide.empty() || wide.front() == L'\uFFFD') return L"(unreadable name)";
    // Keep a whole character: a surrogate pair is two wchar_t.
    const std::size_t take = (wide[0] >= 0xD800 && wide[0] <= 0xDBFF && wide.size() > 1) ? 2 : 1;
    return wide.substr(0, take) + L"***";
}

double signalQualityToDbm(std::uint32_t quality) {
    const std::uint32_t q = std::min<std::uint32_t>(quality, 100);
    return -100.0 + static_cast<double>(q) * 0.5;
}

std::wstring phyName(std::uint32_t t) {
    switch (t) {
        case 4: return L"802.11a";
        case 5: return L"802.11b";
        case 6: return L"802.11g";
        case 7: return L"802.11n";
        case 8: return L"802.11ac";
        case 9: return L"802.11ad";
        case 10: return L"802.11ax";
        case 11: return L"802.11be";
    }
    return L"";
}

DnsKind classifyDnsAddress(std::wstring_view address) {
    address = trim(address);
    if (const auto v4 = parseV4(address)) {
        const auto& a = *v4;
        const bool local = a[0] == 10 || a[0] == 127 || (a[0] == 172 && a[1] >= 16 && a[1] <= 31) || (a[0] == 192 && a[1] == 168) ||
                           (a[0] == 169 && a[1] == 254);
        return local ? DnsKind::Local : DnsKind::Public;
    }
    if (const auto v6 = parseV6(address)) {
        const auto& g = *v6;
        if (g[0] == 0xfec0 && g[1] == 0 && g[2] == 0 && g[3] == 0xffff && g[4] == 0 && g[5] == 0 && g[6] == 0 && g[7] >= 1 && g[7] <= 3)
            return DnsKind::Placeholder;
        bool loopback = g[7] == 1;
        for (int i = 0; i < 7 && loopback; ++i) loopback = g[i] == 0;
        const bool local = loopback || (g[0] & 0xFE00) == 0xFC00 || (g[0] & 0xFFC0) == 0xFE80;
        return local ? DnsKind::Local : DnsKind::Public;
    }
    return DnsKind::Invalid;
}

}  // namespace pchc::network
