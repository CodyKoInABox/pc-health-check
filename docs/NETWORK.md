# Network adapters

`network` reports how each physical network adapter has been behaving: packet errors and
discards, link state, DHCP and DNS configuration, the Wi-Fi signal, and repeated driver resets in
the System log. It is read-only and needs no administrator rights or driver. It sends no packet
and runs no internet test: nothing here says whether "the internet works".

Link speed, duplex and the driver's speed setting are not repeated here; they stay on the
**Devices** page (`net.link_speed_mbps`, `net.duplex`, `net.speed_forced`) and in the
`devices.network-link` rule.

## Layout

| Layer | Files | Role |
|---|---|---|
| Pure core (Linux-tested) | `src/core/network/` | `adapter_info` (snapshot types, error and discard shares, SSID masking, signal to dBm, DNS classification), `network_events` (driver event classification and grouping), `network_report` (components and labels) |
| Rules | `src/core/rules/network.cpp` | `network.error-counters`, `network.driver-resets`, `network.wifi-signal`, `network.config`, `network.overall` |
| Windows I/O | `src/platform/network.*`, `src/platform/eventlog.*` | `GetIfTable2`, `GetAdaptersAddresses`, the Native Wifi API (loaded at run time); the existing event log reader for the System log |
| Collector | `src/collectors/network_collector.*` | `Partial` when the log, an adapter's IP configuration or a Wi-Fi reading could not be read |

The **Network** page (This computer group, after Devices) lists the roll-up, each adapter and any
driver that logged resets without matching an adapter. `pchc_platform_probe --network` prints the
same components and findings.

## What is read

- **Adapters**: `GetIfTable2`, keeping hardware interfaces only (`HardwareInterface` set,
  `FilterInterface` clear), so loopback, tunnels, virtual switches and filter drivers are left out.
  Per adapter: the media connect state and the `InErrors`, `OutErrors`, `InDiscards`,
  `OutDiscards`, unicast and non-unicast packet and octet counters. They count from when the
  adapter was last initialized, normally from boot.
- **IP configuration**: `GetAdaptersAddresses` with gateways: whether IPv4 DHCP is enabled, how
  many DNS servers are on the local network (private, link-local, loopback, unique-local) and how
  many are not, and whether a default gateway is set. The `fec0:0:0:ffff::1-3` entries Windows
  lists when no IPv6 DNS server is set are not real servers and are not counted.
- **Wi-Fi**: for a connected Wi-Fi adapter, `WlanQueryInterface` (current connection):
  signal quality (0-100), receive and transmit link rate and the standard (802.11n/ac/ax). The
  network name is stored as its first character and `***`. `wlanapi.dll` is loaded from System32
  at run time, so a PC without it reports "unavailable" with the reason, never a guess.
- **Driver events** (System log, last 30 days): `Microsoft-Windows-NDIS` 10400 (the adapter was
  reset; the event names the adapter by interface GUID), Intel Wi-Fi `Netwtw*` 5002 (the driver
  found the adapter not functioning properly and reset it) and Intel Ethernet `e1d*`/`e1c*`/...
  27 (link lost). The vendor drivers log under their service name, so their events are attached to the
  adapter whose driver service has that name (`Control\Network\{4D36E972-...}\{GUID}\Connection`
  PnPInstanceId, then `Enum\<instance>` Service; readable without administrator rights). When no
  adapter, or more than one, uses that driver, the events keep their own "driver" component.

## Findings

| Rule | When it is raised |
|---|---|
| `network.error-counters` | **Possible** at 100 or more errors that are 0.1% or more of the packets, or at 1,000 or more discards that are 5% or more. Any smaller non-zero count is information. |
| `network.driver-resets` | **Possible** at 3 or more resets of one adapter or driver in 30 days. One or two are information. Link losses are only counted. |
| `network.wifi-signal` | Information only: one reading is not a diagnosis. Unreadable = "could not verify". |
| `network.config` | Information for connected adapters: DHCP or fixed, DNS server count, gateway. |
| `network.overall` | Ok when nothing is flagged and everything was read; unreadable adapters or System log = "could not verify". |

### Why those numbers

- The share is of the traffic that was offered: received packets delivered + errors + discards,
  plus packets requested for sending. An adapter with no traffic has no share, not a share of 0.
- IEEE 802.3 clause 40.1.1 sets the 1000BASE-T objective at a bit error ratio of 1e-10, roughly
  one bad 1,500-byte frame in 800,000. A healthy link is far below 0.1% of packets in error; a bad
  cable, port or connector shows up in the percents. 0.1% and the 100-error floor are this tool's
  heuristics, not a standard; the floor keeps a handful of errors on an idle adapter from being
  judged.
- Discards happen on healthy links (unwanted multicast, a protocol that is not bound, a burst that
  overflows the receive buffer), so only an extreme share is flagged.
- Resets and link losses: a reset can follow a driver update, sleep or a cable being moved, so one
  or two are information. `e1d` 27 is logged whenever a cable is unplugged or the other end turns
  off, so it is never judged.
- Signal quality maps linearly from 0 (-100 dBm) to 100 (-50 dBm), as Microsoft documents; the
  dBm shown is derived from it, not read from the adapter.

## Limits

- Counters since boot cannot show *when* errors happened; only that they are a large share.
- Events of other vendors' drivers (Realtek, Qualcomm, Broadcom, MediaTek) are not read; only NDIS
  10400 is vendor-neutral. Their adapters still get the counters.
- Intel Wi-Fi `Netwtw` events do not name the adapter, so they are shown per driver.
- Under Wine there is no event log and no Wi-Fi API: the roll-up says "could not verify".
- Verified on real hardware: not yet. Counters, Wi-Fi reading and the three event queries are
  unit-tested against synthetic data and the counter and IP reads were run under Wine.
