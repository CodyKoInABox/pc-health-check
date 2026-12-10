# Uptime and lifetime

The `system.lifetime` collector answers "how long has this PC (and each part) been running?"
using only what Windows and the hardware actually record. It is read-only, needs no
administrator rights and makes no network access. `pchc_platform_probe --lifetime` prints exactly
what the app shows.

Every number on the **Uptime & lifetime** page is one of three kinds, and the page says which:

| Kind | Meaning | Examples |
|---|---|---|
| **Counter** | Kept by the device or Windows itself | Drive power-on hours, kernel uptime |
| **From the event log** | Rebuilt from System log events; a minimum over the log's window | Starts, awake time since `<date>` |
| **Estimate** | Derived from the above with a stated assumption; the source starts with `Estimate:` | GPU on-time |

## Layout

| Layer | Files | Role |
|---|---|---|
| Pure core (Linux-tested) | `src/core/lifetime/power_history.*` | Classifies power events and rebuilds the awake sessions |
| | `src/core/lifetime/edid.*` | EDID base block decoder (maker, model, manufacture week/year) |
| | `src/core/lifetime/lifetime_report.*` | Components, findings, labels |
| Windows I/O | `src/platform/lifetime.*`, `oldestEventUnixMs` in `src/platform/eventlog.*` | Tick counts, registry, SetupAPI device properties, EDID |
| Collector | `src/collectors/lifetime_collector.*` | Reads, builds, reports `Partial` with the reasons |

## Components and keys

| Component | Keys | Source |
|---|---|---|
| `lifetime/uptime` | `lifetime.uptime_h`, `lifetime.kernel_started` | `GetTickCount64` (time since the Windows kernel started) |
| | `lifetime.awake_since_start_h` | `QueryUnbiasedInterruptTime` (the same, minus time asleep or hibernated) |
| | `lifetime.fast_startup` | `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Power\HiberbootEnabled` |
| | `lifetime.last_power_on`, `lifetime.last_power_on_kind`, `lifetime.awake_since_power_on_h` | Newest full or Fast Startup start in the System log |
| `lifetime/history` | `lifetime.log_since`, `lifetime.log_days`, `lifetime.awake_h`, `lifetime.awake_per_day_h`, `lifetime.boots`, `lifetime.cold_boots`, `lifetime.fast_boots`, `lifetime.resumes`, `lifetime.unknown_end_sessions`, `lifetime.unknown_end_short`, `lifetime.unknown_end_median_h`, `lifetime.unknown_end_span_h` (only when there are some), `lifetime.stops_while_off`, `lifetime.event_counts`, `lifetime.unexpected_shutdowns`, `lifetime.log_capped` (only when capped) | System event log, see below |
| `lifetime/gpu/N` | `lifetime.device_first_installed`, `lifetime.device_last_connected` | `DEVPKEY_Device_FirstInstallDate`, `DEVPKEY_Device_LastArrivalDate` (display class, present devices) |
| | `lifetime.gpu_on_hours_estimate`, `lifetime.estimate_from`, `lifetime.estimate_note` | **Estimate**, see "Graphics card" |
| `lifetime/monitor/N` | `lifetime.monitor_maker`, `lifetime.monitor_model`, `lifetime.monitor_made`, `lifetime.device_first_installed` | Monitor EDID (`Device Parameters\EDID`, read through `SetupDiOpenDevRegKey` with `KEY_READ`) |

Drive lifetime counters are not repeated here: they are read by the storage collector
(`nvme.power_on_hours`, `nvme.power_cycles`, `nvme.unsafe_shutdowns`, `nvme.data_written_gb`;
`ata.power_on_hours`, `ata.power_cycles`, `ata.host_written_gb`) and the Overview page shows them
next to the Windows-side history.

## Uptime and Fast Startup

`GetTickCount64` counts from the moment the Windows kernel started. With **Fast Startup** (on by
default), *Shut down* hibernates the kernel instead of closing it, and the next power-on resumes
it, so uptime carries on across shutdowns; only *Restart* resets it. The collector therefore also
reports the **last power-on** from the event log (Kernel-Boot 27, see below). When Fast Startup is
on and the last power-on is more than 10 minutes after the kernel start, it adds the Info finding
`lifetime.fast-startup-uptime` explaining why Task Manager's uptime is long.

## Power-on history from the System log

Events read (System log, whole retention window, no message rendering):

| Event | Provider | Marker |
|---|---|---|
| 12 "The operating system started" | Microsoft-Windows-Kernel-General | Start (full boot) |
| 27 "The boot type was 0xN" | Microsoft-Windows-Kernel-Boot | Start; `BootType` 0 = full boot, 1 = Fast Startup, 2 = resume from hibernation |
| 107 "The system has resumed from sleep" | Microsoft-Windows-Kernel-Power | Start (resume) |
| 1 "The system has returned from a low power state" | Microsoft-Windows-Power-Troubleshooter | Start (resume); its `SleepTime` field also gives a Stop at the moment the PC went to sleep |
| 6005 "The Event log service was started" | EventLog | Start (full boot) |
| 13 "The operating system is shutting down" | Microsoft-Windows-Kernel-General | Stop |
| 42 "The system is entering sleep" | Microsoft-Windows-Kernel-Power | Stop (sleep, hibernation, Fast Startup shutdown) |
| 109 "The kernel power manager has initiated a shutdown transition" | Microsoft-Windows-Kernel-Power | Stop |
| 6006 "The Event log service was stopped" | EventLog | Stop |
| 1074 "... has initiated the power off / restart" | User32 | Stop |
| 41 "The system has rebooted without cleanly shutting down first" | Microsoft-Windows-Kernel-Power | Crash (counted only) |
| 6008 "The previous system shutdown ... was unexpected" | EventLog | Crash (counted only) |

How the timeline is built (`buildPowerHistory`, unit-tested):

1. Markers of the same kind within 5 minutes of each other form one transition (a boot logs 27,
   12 and 6005 within seconds). Crash markers are counted separately because they are written in
   the middle of the next boot's own start markers.
2. A start group with BootType 1 is a **Fast Startup start**; with 12, 6005 or BootType 0 a
   **full start**; otherwise (107, Troubleshooter 1, BootType 2) a **resume**.
3. A session runs from a start to the next stop. Time between a stop and the next start (sleep,
   hibernation, switched off) is not counted, so totals are **awake time**.
4. A start that follows a start with no stop in between means the earlier session ended without
   a recorded end (a crash, reset or power loss, or a sleep Windows did not log as Kernel-Power
   42; the wake event's `SleepTime` closes the ones it can; on a real Windows 10 PC with 753 resumes it changed none of the 391 unknown ends, so those have another cause that is not known yet): its end is unknown, so it is counted in
   `lifetime.unknown_end_sessions` and its time is left out. Totals are therefore a **minimum**.
   `lifetime.unknown_end_short` counts those whose next start came within 10 minutes;
   `lifetime.unknown_end_median_h` and `lifetime.unknown_end_span_h` give the median and the total
   time from such a start to the next start (an upper bound of the awake time left out);
   `lifetime.stops_while_off` counts stops with no start before them; `lifetime.event_counts`
   lists how many records of each kind the log held (for example `Kernel-Power 107: 700`), so a
   report shows whether the starts and the stops come in matching numbers. When there
   are more of them than logged unexpected shutdowns, the finding says so instead of calling them
   crashes: the unexpected shutdowns (Kernel-Power 41 / EventLog 6008) are counted separately.
5. If the log begins in the middle of a session (the first marker is a stop), that session is
   counted from the oldest record of the log: the log only records while Windows is running.
6. The window is the oldest record still in the System log (`oldestEventUnixMs`). If a query hits
   the 20 000-record cap, the window is shortened to what was read and `lifetime.log_capped` is set.

Limits, stated in the finding and the page:

- The System log is a ring buffer (20 MB by default), so the history usually covers weeks to a
  few months, not the PC's life. The window start is shown with every number.
- Clearing the log, changing the clock, or an image restore shortens or distorts the history.
  Markers outside `[log start, now]` are ignored.
- Hours are rounded to 0.1 h.

## Graphics card

There is **no per-GPU lifetime power-on counter** that a program can read on Windows:

- **NVML** (the NVIDIA management library behind `nvidia-smi`) has temperatures, clocks, power,
  ECC and retired-page counters, and `nvmlDeviceGetTotalEnergyConsumption`, which counts energy
  only *since the driver was last loaded*. It has no power-on hours.
- **WMI** (`Win32_VideoController`), **DXGI** and the display adapter's registry keys describe the
  adapter and driver; none records running time.
- **AMD ADLX / Intel** libraries likewise expose no lifetime hours for consumer cards.

What Windows does record is when the card was first installed
(`DEVPKEY_Device_FirstInstallDate`) and last connected (`DEVPKEY_Device_LastArrivalDate`). These
are also what PowerShell shows with
`Get-PnpDeviceProperty -InstanceId <id> -KeyName DEVPKEY_Device_FirstInstallDate`, and uptime
commands such as `(Get-CimInstance Win32_OperatingSystem).LastBootUpTime` or `Get-WinEvent` on the
System log are the usual source of "hours on". So the GPU on-time is an **estimate**: the Windows
awake time from the event log since `max(first install date, log start)`, on the assumption that
the card is powered whenever Windows is awake. Its source starts with `Estimate:`, and
`lifetime.estimate_note` says whether it covers the card's whole life or only the log window
(then the real total is higher). Without an install date or a readable log it is unavailable
with the reason, never zero.

Software display devices (Microsoft Basic Display, Remote Display, Hyper-V Video) are skipped. So are
displays added by a driver rather than a card: when a PCI adapter is present, devices on the ROOT or
software bus (a VR headset's "Meta Virtual Monitor", virtual monitors) get no GPU estimate.

## Monitor

The EDID block the monitor sent to Windows gives the maker's PNP id, the model name and the
manufacture week and year (or a model year). The block is checked (header, checksum, valid
letters); a damaged or missing EDID is unavailable with the reason. The serial number descriptor is
never decoded. A manufacture year in the future is discarded.

## Findings

| Id | Status | When |
|---|---|---|
| `lifetime.history` | Info / Unavailable | Summary of the power-on history; Unavailable when the log cannot be read or has no markers |
| `lifetime.fast-startup-uptime` | Info | Fast Startup is on and the last power-on is later than the kernel start |

These are descriptive collector findings (like `system.uptime`), not rules: nothing here is
judged good or bad.
