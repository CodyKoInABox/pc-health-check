# Devices and drivers

The `devices.drivers` collector lists every device Windows reports as present and judges the
state of its driver. It reads only; it never installs, enables, disables or updates anything.

## What is read

| Fact | Source | Needs admin |
|---|---|---|
| Class, name, maker, hardware id, bus | SetupAPI (`SetupDiGetClassDevsW` with `DIGCF_PRESENT`, `SetupDiGetDevicePropertyW`) | No |
| Driver provider, version, date, INF name | SetupAPI driver properties | No |
| Problem code | CfgMgr32 `CM_Get_DevNode_Status` (code only when `DN_HAS_PROBLEM` is set) | No |
| Driver signed, signer | WMI `Win32_PnPSignedDriver` (`IsSigned`, `Signer`) | No |
| Link up, link speed, duplex, wired | WMI `MSFT_NetAdapter` (`ROOT\StandardCimv2`) | No |
| Fastest speed a wired adapter offers, speed fixed | The driver's own `*SpeedDuplex` setting under `HKLM\SYSTEM\CurrentControlSet\Control\Class\<driver key>` (read only) | No |

Nothing is guessed: a property Windows does not return is `Unavailable` with the reason. If
WMI fails altogether the collector finishes `Partial` and the roll-up says signatures were not
checked.

## Rules

| Rule | Verdict |
|---|---|
| `devices.problem-code` | The Device Manager problem code in plain language (`core/devices/problem_codes.cpp`, codes 1 to 54). *Confirmed* when Windows itself says the device does not work (10, 31, 39, 43, 52 and similar); *Possible* for incomplete or possibly transient states (a restart is needed, an incomplete resource list); *Info* for a device off on purpose: **code 22 (disabled) is never a problem**. Unknown codes are *Possible* and say that this tool has no description for them. |
| `devices.no-driver` | Code 28, no driver installed: *Possible* (many devices, such as a card reader no one uses, work without one). |
| `devices.driver-age` | A vendor driver five years old or older for network, storage controller, USB or chipset (`System`) devices: *Possible*, a maintenance hint. A driver date is the date the package was built, so only a heuristic. Microsoft's own drivers carry the Windows build date and are not judged. |
| `devices.driver-unsigned` | Windows reports the installed driver as not signed: *Possible* (not for code 52, which is already confirmed by the problem code). |
| `devices.network-link` | A connected wired adapter whose link speed is below the fastest speed its driver offers (a gigabit adapter at 100 Mbps), or at half duplex: *Possible*. The advice differs when the speed setting is fixed in the driver. Wireless and virtual adapters are not judged. If the driver does not list its speeds the capability is `Unavailable` and the rule says it could not verify. |
| `devices.overall` | One *Ok* on the roll-up when no device has a problem code that is Possible or Confirmed; *could not verify* when signatures could not be read. |

Only devices with something to report produce findings, so a healthy PC with a thousand
devices does not get a thousand "OK" lines.

### Boundary with the graphics checks

Display adapters are **not** judged for driver age here: the graphics checks own the display
driver and PCIe facts, so a graphics driver is never reported twice. A display device with a
problem code is still reported by `devices.problem-code` (under Graphics) because Windows
reports that code for every class. The fact keys are in `core/rules/facts.h` under
"Devices and drivers" (`kDeviceClass`, `kDeviceProblemCode`, `kDriverAgeDays`, ...).

### Not covered yet

- Hidden or phantom (not present) devices: not enumerated.
- USB link speed (a USB 3 device on a USB 2 port): not read.
- Driver rollback or newer-driver checks: they would need the internet.

## Privacy

- Component ids are `devices/` plus a one-way hash of the instance id; instance ids can embed
  serial numbers and are never printed.
- Only the first hardware id is kept. In a Bluetooth hardware id the last three bytes of the
  device address are masked, and a Bluetooth device whose name its owner chose is shown as
  "Bluetooth device".

## The Devices tab

A dense list: the first group "Devices that need attention" holds devices with a possible or
confirmed finding, worst first; then one group per class with its device count. Selecting a
device shows its findings in plain language and every fact with the source it came from.

## Testing

Pure logic (problem codes, snapshots, rules, view) is covered by host tests. The SetupAPI,
CfgMgr32 and WMI calls need a Windows machine with real devices: under Wine they only
return a handful of devices without names or drivers (`pchc_platform_probe --devices`).
