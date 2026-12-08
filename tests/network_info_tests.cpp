#include <cmath>

#include "core/network/adapter_info.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::network;

namespace {

std::vector<std::uint8_t> bytes(const char* s) { return std::vector<std::uint8_t>(s, s + std::char_traits<char>::length(s)); }

}  // namespace

TEST_CASE("network: rates divide errors and discards by the traffic that was offered") {
    Counters c;
    c.inUcastPkts = 900'000;
    c.inNUcastPkts = 100'000;
    c.outUcastPkts = 1'000'000;
    c.inErrors = 1'000;
    c.inDiscards = 1'000;
    c.outErrors = 1'000;
    const Rates r = rates(c);
    CHECK(r.packets == 2'000'000);
    CHECK(r.errors == 2'000);
    CHECK(r.discards == 1'000);
    // Offered: 1,000,000 delivered + 1,000 errors + 1,000 discards in, 1,000,000 requested out.
    CHECK(r.errorPct && std::fabs(*r.errorPct - 2000.0 * 100 / 2'002'000.0) < 1e-9);
    CHECK(r.discardPct && std::fabs(*r.discardPct - 1000.0 * 100 / 2'002'000.0) < 1e-9);
}

TEST_CASE("network: no traffic means no ratio, never zero or infinity") {
    const Rates r = rates(Counters{});
    CHECK(!r.errorPct && !r.discardPct);
    CHECK(r.packets == 0);
    Counters onlyErrors;
    onlyErrors.inErrors = 5;
    CHECK(rates(onlyErrors).errorPct && *rates(onlyErrors).errorPct == 100.0);
}

TEST_CASE("network: guids are compared without braces or case") {
    CHECK(normalizeGuid(L"{3D03B11E-98A0-4304-84E2-CD3AAE8EFE1D}") == L"3d03b11e-98a0-4304-84e2-cd3aae8efe1d");
    CHECK(normalizeGuid(L" 3d03B11e-98A0-4304-84E2-CD3AAE8EFE1D ") == L"3d03b11e-98a0-4304-84e2-cd3aae8efe1d");
    CHECK(normalizeGuid(L"") == L"");
}

TEST_CASE("network: SSIDs are masked to one character") {
    CHECK(maskSsid(bytes("HomeWiFi")) == L"H***");
    CHECK(maskSsid(bytes("A")) == L"A***");
    CHECK(maskSsid({}) == L"(hidden network)");
    CHECK(maskSsid(bytes("\xC3\xA9t\xC3\xA9")) == L"\u00E9***");  // "été": a whole character, not a byte
    CHECK(maskSsid({0xFF, 0xFE}) == L"(unreadable name)");
    CHECK(maskSsid(bytes("HomeWiFi")).find(L"ome") == std::wstring::npos);
}

TEST_CASE("network: signal quality maps linearly from -100 to -50 dBm") {
    CHECK(signalQualityToDbm(0) == -100.0);
    CHECK(signalQualityToDbm(100) == -50.0);
    CHECK(signalQualityToDbm(50) == -75.0);
    CHECK(signalQualityToDbm(250) == -50.0);  // out of range is clamped, not extrapolated
}

TEST_CASE("network: PHY types are named, unknown ones are empty") {
    CHECK(phyName(7) == L"802.11n");
    CHECK(phyName(8) == L"802.11ac");
    CHECK(phyName(10) == L"802.11ax");
    CHECK(phyName(0) == L"");
    CHECK(phyName(99) == L"");
}

TEST_CASE("network: IPv4 DNS servers are local or public") {
    CHECK(classifyDnsAddress(L"192.168.1.1") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"10.0.0.2") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"172.16.0.1") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"172.31.255.255") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"172.32.0.1") == DnsKind::Public);
    CHECK(classifyDnsAddress(L"169.254.10.1") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"127.0.0.1") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"8.8.8.8") == DnsKind::Public);
    CHECK(classifyDnsAddress(L"1.1.1.1") == DnsKind::Public);
    CHECK(classifyDnsAddress(L"192.169.1.1") == DnsKind::Public);
}

TEST_CASE("network: IPv6 DNS servers, with the site-local placeholders left out") {
    CHECK(classifyDnsAddress(L"fe80::1%12") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"fd00::53") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"::1") == DnsKind::Local);
    CHECK(classifyDnsAddress(L"2001:4860:4860::8888") == DnsKind::Public);
    CHECK(classifyDnsAddress(L"fec0:0:0:ffff::1") == DnsKind::Placeholder);
    CHECK(classifyDnsAddress(L"fec0:0:0:ffff::3") == DnsKind::Placeholder);
    CHECK(classifyDnsAddress(L"fec0:0:0:ffff::4") == DnsKind::Public);  // not one of the three placeholders
}

TEST_CASE("network: malformed addresses are invalid, never classified by guesswork") {
    for (const wchar_t* bad : {L"", L"abc", L"1.2.3", L"1.2.3.4.5", L"256.1.1.1", L"1..2.3", L"::g", L"1::2::3", L"12345::1", L"1:2:3:4:5:6:7:8:9"})
        CHECK(classifyDnsAddress(bad) == DnsKind::Invalid);
}
