# Configuration and bottlenecks

`config` lists settings that can hold a PC back. It is read-only and needs no administrator
rights, driver or network access. It never enables, disables or changes anything; every
recommendation tells the user where to change the setting themselves.

Most bottleneck checks already live with the collector that owns the data, and this
collector does not repeat them:

| Check | Owner | Rule / finding |
|---|---|---|
| RAM below its rated speed (XMP / EXPO off) | system overview facts | `memory.speed-below-rated` |
| RAM below its kit's part-number speed (XMP / EXPO off) | memory collector | `memory.xmp-speed` |
| Single-channel memory with free slots, mixed modules | memory collector | `memory.channels`, `memory.mixed-modules` |
| No page file; fixed page file far smaller than RAM | memory collector | `memory.no-pagefile`, `memory.pagefile-small` |
| Commit near its limit | memory collector | `memory.commit-peak` |
| Power saver plan while plugged in | processor collector facts | `config.power-plan` |
| Graphics card on fewer PCIe lanes than it supports | GPU collector facts | `gpu.pcie-link-width` (speed is not judged: it drops at idle by design) |
| Low free space (system drive included) | storage collector facts | `storage.volume.free-space` (now also tagged bottleneck) |
| Firmware age | system overview facts | `config.bios-age` (>= 10 years is now *possible*) |

## Layout

| Layer | Files | Role |
|---|---|---|
| Pure core (Linux-tested) | `src/core/config/` | `startup` decodes Task Manager's switches and counts entries; `display` finds the best refresh rate at a resolution; `config_report` builds components; `labels` names the keys |
| Rules | `src/core/rules/config.cpp` | `config.startup-programs`, `config.display-refresh`, `config.graphics-settings`, `config.nvme-link` |
| Windows I/O | `src/platform/config_state.*`, `src/platform/device_props.*` | Registry (`KEY_READ`), known folders, Task Scheduler 2.0 getters, `EnumDisplayDevices` / `EnumDisplaySettingsEx`, `GetDpiForMonitor` (shcore, loaded at run time), SetupAPI / CfgMgr32 device properties |
| Collector | `src/collectors/config_collector.*` | `Partial` when a startup place, the display modes or the controller list could not be read |

`pchc_platform_probe --config` prints the components and findings; `--smoke` checks that the
Run keys, Startup folders and controller list are readable.

## What is read

- **Startup programs**: HKCU and HKLM `Run` / `RunOnce`, 64- and 32-bit views; the user and
  all-users Startup folders; Task Scheduler tasks with a logon trigger, skipping the
  `\Microsoft\` folder (Windows' own tasks). Task Manager's on/off switch comes from
  `Explorer\StartupApproved\{Run, Run32, StartupFolder}`: the first byte's low bit set means
  disabled. Tasks the user may not read are simply not listed, so the count can be low
  without administrator rights; a place that fails entirely is listed under "Could not read"
  and the count reads "at least N".
- **Displays**: every display attached to the desktop, its current mode, the modes the driver
  offers for that monitor (without `EDS_RAWMODE`, so only modes the monitor accepts), and
  the effective DPI shown as a scaling percentage. A refresh rate of 0 or 1 means "hardware
  default" and is reported as unavailable, never as 0 Hz.
- **Graphics settings**: `VisualFXSetting` (HKCU), `AutoGameModeEnabled` (HKCU GameBar; not set
  means on, the default since Windows 10 1703) and `HwSchMode` (HKLM GraphicsDrivers; 2 on,
  1 off, not set = Windows decides for the GPU and driver).
- **NVMe links**: storage controllers whose compatible IDs carry PCI class `01 08`, the
  current and maximum link width and generation from the PCI driver, and the drive behind
  the controller (its first child device).

## Findings and honesty

- `config.startup-programs`: information, or *possible* (bottleneck) from 25 enabled entries.
  The threshold is a heuristic; no single entry is judged.
- `config.display-refresh`: *possible* when the current rate is at least 2 Hz below the best
  mode at the same resolution (so 59 vs 60 Hz is not flagged). Modes at other resolutions
  are shown but not compared. The cable or port can be the limit, which the finding says.
- `config.graphics-settings`: information only.
- `config.nvme-link`: fewer lanes than the drive supports is *possible*; a lower generation is
  information, because power saving can lower the speed of an idle link.

## Bottlenecks summary

The By category page has a **Bottlenecks** section: every confirmed or possible finding tagged
*bottleneck*, or *misconfiguration* without *security*, confirmed first and report order
otherwise. It restates findings; it does not score or weight them. Selecting one shows the
plain-language explanation and the recommendation in the details pane. Security settings
(firewall, UAC, SMBv1) stay in their own sections.
