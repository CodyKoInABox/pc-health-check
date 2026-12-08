#include "platform/network.h"

// Winsock headers define the address types iphlpapi uses; nothing from ws2_32 is linked.
#include <winsock2.h>
#include <ws2ipdef.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <objbase.h>

#include <iphlpapi.h>
#include <netioapi.h>
#include <wlanapi.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>

#include "platform/dll.h"
#include "platform/registry.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

using network::AdapterKind;
using network::AdapterSnapshot;
using network::IpConfig;
using network::MediaState;
using network::WifiLink;

constexpr ULONG kIfTypeEthernet = 6;   // IF_TYPE_ETHERNET_CSMACD
constexpr ULONG kIfTypeWifi = 71;      // IF_TYPE_IEEE80211

struct IfTableDeleter {
    void operator()(MIB_IF_TABLE2* t) const { FreeMibTable(t); }
};

std::wstring guidText(const GUID& g) {
    wchar_t buf[64];
    return StringFromGUID2(g, buf, 64) > 0 ? network::normalizeGuid(buf) : std::wstring();
}

std::wstring ipv4Text(const SOCKADDR_IN& a) {
    const auto* b = reinterpret_cast<const unsigned char*>(&a.sin_addr);
    wchar_t buf[32];
    std::swprintf(buf, 32, L"%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
    return buf;
}

std::wstring ipv6Text(const SOCKADDR_IN6& a) {
    const auto* w = reinterpret_cast<const unsigned char*>(&a.sin6_addr);
    wchar_t buf[64];
    std::swprintf(buf, 64, L"%x:%x:%x:%x:%x:%x:%x:%x", (w[0] << 8) | w[1], (w[2] << 8) | w[3], (w[4] << 8) | w[5], (w[6] << 8) | w[7],
                  (w[8] << 8) | w[9], (w[10] << 8) | w[11], (w[12] << 8) | w[13], (w[14] << 8) | w[15]);
    return buf;
}

// IP configuration by interface index (IPv4 and IPv6 index may differ).
Result<std::map<ULONG, IpConfig>> readIpConfig() {
    constexpr ULONG kFlags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_INCLUDE_GATEWAYS;
    ULONG size = 32 * 1024;
    std::unique_ptr<unsigned char[]> buffer;
    ULONG rc = ERROR_BUFFER_OVERFLOW;
    for (int attempt = 0; attempt < 4 && rc == ERROR_BUFFER_OVERFLOW; ++attempt) {
        buffer = std::make_unique<unsigned char[]>(size);
        rc = GetAdaptersAddresses(AF_UNSPEC, kFlags, nullptr, reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.get()), &size);
    }
    if (rc != NO_ERROR) return Result<std::map<ULONG, IpConfig>>::fail(L"GetAdaptersAddresses failed: " + win32ErrorMessage(rc));

    std::map<ULONG, IpConfig> out;
    for (auto* a = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.get()); a; a = a->Next) {
        IpConfig c;
        c.dhcpV4 = (a->Flags & IP_ADAPTER_DHCP_ENABLED) != 0;
        for (auto* d = a->FirstDnsServerAddress; d; d = d->Next) {
            if (!d->Address.lpSockaddr) continue;
            std::wstring text;
            if (d->Address.lpSockaddr->sa_family == AF_INET) text = ipv4Text(*reinterpret_cast<SOCKADDR_IN*>(d->Address.lpSockaddr));
            else if (d->Address.lpSockaddr->sa_family == AF_INET6) text = ipv6Text(*reinterpret_cast<SOCKADDR_IN6*>(d->Address.lpSockaddr));
            switch (network::classifyDnsAddress(text)) {
                case network::DnsKind::Local: ++c.dnsLocal; break;
                case network::DnsKind::Public: ++c.dnsPublic; break;
                default: break;
            }
        }
        c.defaultGateway = a->FirstGatewayAddress != nullptr;
        if (a->IfIndex != 0) out[a->IfIndex] = c;
        if (a->Ipv6IfIndex != 0 && a->Ipv6IfIndex != a->IfIndex) {
            // The IPv6 index names the same adapter; keep the IPv4 entry's DHCP flag if both exist.
            out.emplace(a->Ipv6IfIndex, c);
        }
    }
    return out;
}

// --- Native Wifi API, loaded at run time ------------------------------------------------

using WlanOpenHandleFn = DWORD(WINAPI*)(DWORD, PVOID, PDWORD, PHANDLE);
using WlanCloseHandleFn = DWORD(WINAPI*)(HANDLE, PVOID);
using WlanEnumInterfacesFn = DWORD(WINAPI*)(HANDLE, PVOID, PWLAN_INTERFACE_INFO_LIST*);
using WlanQueryInterfaceFn = DWORD(WINAPI*)(HANDLE, const GUID*, WLAN_INTF_OPCODE, PVOID, PDWORD, PVOID*, PWLAN_OPCODE_VALUE_TYPE);
using WlanFreeMemoryFn = VOID(WINAPI*)(PVOID);

class WlanSession {
public:
    static Result<std::unique_ptr<WlanSession>> open() {
        auto lib = DynamicLibrary::loadSystem(L"wlanapi.dll");
        if (!lib) return Result<std::unique_ptr<WlanSession>>::fail(L"The Wi-Fi API (wlanapi.dll) is not installed: " + lib.error());
        auto s = std::unique_ptr<WlanSession>(new WlanSession(std::move(*lib)));
        s->openFn_ = s->lib_.proc<WlanOpenHandleFn>("WlanOpenHandle");
        s->closeFn_ = s->lib_.proc<WlanCloseHandleFn>("WlanCloseHandle");
        s->enumFn_ = s->lib_.proc<WlanEnumInterfacesFn>("WlanEnumInterfaces");
        s->queryFn_ = s->lib_.proc<WlanQueryInterfaceFn>("WlanQueryInterface");
        s->freeFn_ = s->lib_.proc<WlanFreeMemoryFn>("WlanFreeMemory");
        if (!s->openFn_ || !s->closeFn_ || !s->enumFn_ || !s->queryFn_ || !s->freeFn_)
            return Result<std::unique_ptr<WlanSession>>::fail(L"The Wi-Fi API is missing functions this tool needs");
        DWORD version = 0;
        const DWORD rc = s->openFn_(2, nullptr, &version, &s->handle_);
        if (rc != ERROR_SUCCESS)
            return Result<std::unique_ptr<WlanSession>>::fail(L"The Wi-Fi service could not be opened: " + win32ErrorMessage(rc));
        return s;
    }
    ~WlanSession() {
        if (handle_ && closeFn_) closeFn_(handle_, nullptr);
    }
    WlanSession(const WlanSession&) = delete;
    WlanSession& operator=(const WlanSession&) = delete;

    Result<WifiLink> link(const std::wstring& guid) {
        PWLAN_INTERFACE_INFO_LIST list = nullptr;
        DWORD rc = enumFn_(handle_, nullptr, &list);
        if (rc != ERROR_SUCCESS) return Result<WifiLink>::fail(L"The Wi-Fi interfaces could not be listed: " + win32ErrorMessage(rc));
        const GUID* target = nullptr;
        WLAN_INTERFACE_STATE state = wlan_interface_state_not_ready;
        for (DWORD i = 0; i < list->dwNumberOfItems; ++i) {
            if (guidText(list->InterfaceInfo[i].InterfaceGuid) == guid) {
                target = &list->InterfaceInfo[i].InterfaceGuid;
                state = list->InterfaceInfo[i].isState;
                break;
            }
        }
        Result<WifiLink> result = Result<WifiLink>::fail(L"The Wi-Fi service does not list this adapter");
        if (target && state != wlan_interface_state_connected) {
            result = Result<WifiLink>::fail(L"The adapter is not associated with a Wi-Fi network");
        } else if (target) {
            PVOID data = nullptr;
            DWORD size = 0;
            rc = queryFn_(handle_, target, wlan_intf_opcode_current_connection, nullptr, &size, &data, nullptr);
            if (rc != ERROR_SUCCESS || !data || size < sizeof(WLAN_CONNECTION_ATTRIBUTES)) {
                result = Result<WifiLink>::fail(L"The Wi-Fi connection could not be read: " + win32ErrorMessage(rc ? rc : ERROR_INVALID_DATA));
            } else {
                const auto* attr = static_cast<const WLAN_CONNECTION_ATTRIBUTES*>(data);
                const auto& assoc = attr->wlanAssociationAttributes;
                WifiLink w;
                const ULONG n = std::min<ULONG>(assoc.dot11Ssid.uSSIDLength, DOT11_SSID_MAX_LENGTH);
                w.ssidMasked = network::maskSsid(std::vector<std::uint8_t>(assoc.dot11Ssid.ucSSID, assoc.dot11Ssid.ucSSID + n));
                w.signalQuality = std::min<ULONG>(assoc.wlanSignalQuality, 100);
                w.rxKbps = assoc.ulRxRate;
                w.txKbps = assoc.ulTxRate;
                w.phy = network::phyName(static_cast<std::uint32_t>(assoc.dot11PhyType));
                result = w;
            }
            if (data) freeFn_(data);
        }
        freeFn_(list);
        return result;
    }

private:
    explicit WlanSession(DynamicLibrary lib) : lib_(std::move(lib)) {}
    DynamicLibrary lib_;
    HANDLE handle_ = nullptr;
    WlanOpenHandleFn openFn_ = nullptr;
    WlanCloseHandleFn closeFn_ = nullptr;
    WlanEnumInterfacesFn enumFn_ = nullptr;
    WlanQueryInterfaceFn queryFn_ = nullptr;
    WlanFreeMemoryFn freeFn_ = nullptr;
};

// The service of the adapter's driver: the network class key maps the interface GUID to its
// device instance, and the device's Enum key names the service. Both are readable without
// administrator rights. Empty when either is missing.
std::wstring driverServiceOf(const std::wstring& guid) {
    const auto instance = readRegistryString(
        RegHive::LocalMachine,
        L"SYSTEM\\CurrentControlSet\\Control\\Network\\{4D36E972-E325-11CE-BFC1-08002BE10318}\\{" + guid + L"}\\Connection",
        L"PnPInstanceId");
    if (!instance || instance->empty()) return {};
    const auto service = readRegistryString(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Enum\\" + *instance, L"Service");
    return service ? *service : std::wstring{};
}

MediaState mediaOf(NET_IF_MEDIA_CONNECT_STATE s) {
    switch (s) {
        case MediaConnectStateConnected: return MediaState::Connected;
        case MediaConnectStateDisconnected: return MediaState::Disconnected;
        default: return MediaState::Unknown;
    }
}

}  // namespace

Result<std::vector<AdapterSnapshot>> scanNetworkAdapters(const std::atomic<bool>* cancel) {
    MIB_IF_TABLE2* raw = nullptr;
    const DWORD rc = GetIfTable2(&raw);
    if (rc != NO_ERROR) return Result<std::vector<AdapterSnapshot>>::fail(L"GetIfTable2 failed: " + win32ErrorMessage(rc));
    std::unique_ptr<MIB_IF_TABLE2, IfTableDeleter> table(raw);

    struct Row {
        AdapterSnapshot snap;
        ULONG index = 0;
        ULONG ipv6Index = 0;
    };
    std::vector<Row> rows;
    for (ULONG i = 0; i < table->NumEntries; ++i) {
        const MIB_IF_ROW2& r = table->Table[i];
        if (!r.InterfaceAndOperStatusFlags.HardwareInterface || r.InterfaceAndOperStatusFlags.FilterInterface) continue;
        Row row;
        row.index = r.InterfaceIndex;
        AdapterSnapshot& a = row.snap;
        a.guid = guidText(r.InterfaceGuid);
        a.description = r.Description;
        a.driverService = driverServiceOf(a.guid);
        a.kind = r.Type == kIfTypeEthernet ? AdapterKind::Ethernet : r.Type == kIfTypeWifi ? AdapterKind::WiFi : AdapterKind::Other;
        a.media = mediaOf(r.MediaConnectState);
        network::Counters& c = a.counters;
        c.inOctets = r.InOctets;
        c.outOctets = r.OutOctets;
        c.inUcastPkts = r.InUcastPkts;
        c.inNUcastPkts = r.InNUcastPkts;
        c.outUcastPkts = r.OutUcastPkts;
        c.outNUcastPkts = r.OutNUcastPkts;
        c.inErrors = r.InErrors;
        c.outErrors = r.OutErrors;
        c.inDiscards = r.InDiscards;
        c.outDiscards = r.OutDiscards;
        rows.push_back(std::move(row));
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.snap.description < b.snap.description; });

    const auto ip = readIpConfig();
    for (Row& row : rows) {
        if (!ip) {
            row.snap.ip = Result<IpConfig>::fail(ip.error());
        } else if (const auto it = ip->find(row.index); it != ip->end()) {
            row.snap.ip = it->second;
        } else {
            row.snap.ip = Result<IpConfig>::fail(L"Windows lists no address configuration for this adapter");
        }
    }

    std::unique_ptr<WlanSession> wlan;
    std::wstring wlanError;
    bool wlanTried = false;
    for (Row& row : rows) {
        if (cancel && cancel->load()) break;
        if (row.snap.kind != AdapterKind::WiFi || row.snap.media != MediaState::Connected) continue;
        if (!wlanTried) {
            wlanTried = true;
            auto s = WlanSession::open();
            if (s) wlan = std::move(*s);
            else wlanError = s.error();
        }
        row.snap.wifi = wlan ? wlan->link(row.snap.guid) : Result<WifiLink>::fail(wlanError);
    }

    std::vector<AdapterSnapshot> out;
    out.reserve(rows.size());
    for (Row& row : rows) out.push_back(std::move(row.snap));
    return out;
}

}  // namespace pchc::platform
