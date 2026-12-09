# Rule catalogue

How PC Health Check turns collected facts into findings. The rules live in
`src/core/rules/`, are pure functions (no Windows calls, no clock) and are unit-tested on
Linux with synthetic evidence (`tests/*_rules_tests.cpp`).

## What a status means

| Status | Meaning |
|---|---|
| **Confirmed** (shown as *Problem*) | The drive, Windows or the hardware itself reported it, or two independent sources agree. |
| **Possible** | The evidence suggests a problem but does not prove it. Heuristic limits only ever produce *possible*, never *confirmed*. |
| **Unavailable** | The check did not run or could not read its data. The reason is shown verbatim and nothing is claimed either way. |
| **Ok** | Checked, and the evidence says healthy. This is a statement about the moment of the check. |
| **Info** | A neutral fact, or a note without a verdict (for example firmware age). |

Tags add a second question without adding statuses: **wear**, **maintenance**,
**bottleneck**, **configuration**, **security**.

## How a rule works

1. A collector writes *facts*: properties on components with a documented key, type and unit
   (`src/core/rules/facts.h`). A value it could not read is `Unavailable{reason}`.
2. A rule reads only those keys. A **missing** key means "this collector does not provide it":
   no finding. An **unavailable** key produces a *could not verify* finding with the collector's
   reason. A value of the wrong type is treated as missing, never guessed.
3. Every finding carries the properties it was based on as **evidence** (source and raw value).
4. Correlation rules combine findings from different sources (for example event-log disk
   errors plus drive-reported damage).
5. Collector runs that were skipped, failed, cancelled or partial become *could not verify*
   findings in their category (`coverage.collector`). Opt-in active tests that were not
   selected are not reported as unverified.

There is **no score**. A category shows the counts of its findings; the By category page regroups
findings by status and tag (see below). Any future number must be a documented function of
findings.

## Thresholds

All limits are in `src/core/rules/thresholds.h`, each labelled *spec* (defined by a standard or by
the drive itself), *vendor* (typical data-sheet limits) or *heuristic* (rule of thumb, no
authoritative limit). Highlights:

- NVMe: any critical-warning bit, available spare at or below the drive's own threshold, or
  100 % endurance used is **confirmed** (NVMe base spec). 80 % used is a heuristic early warning.
- ATA: any non-zero reallocated, pending, offline-uncorrectable or reported-uncorrectable count
  is **possible** (Backblaze's drive statistics, heuristic). An attribute beyond the drive's own
  threshold is **confirmed**.
- Temperature: the drive's own warning and critical temperatures when published; otherwise 60 C
  for hard drives and 70 C for SSDs (vendor data sheets).
- Free space: under 10 % is **possible**, under 1 GiB **confirmed** (heuristic).
- Crash counts: one is **possible**, three or more **confirmed** (heuristic). WHEA hardware
  errors are **confirmed** from the first one.
- Battery wear is `(design - full charge) / design`, from the battery's own two figures: 20 %
  info, 40 % possible, 60 % confirmed.

## By category page sections

Each section is a regrouping of findings, nothing more:

| Section | Contents |
|---|---|
| Problems | Findings with status *Confirmed* |
| Needs attention | Findings with status *Possible* |
| Wear | Findings tagged *wear*, any status except unavailable, worst first |
| Recommended actions | The distinct recommendations of confirmed, possible and info findings, worst first, with the subjects they apply to |
| Could not verify | Findings with status *Unavailable* (including checks that did not complete) |
| Working fine | Findings with status *Ok* |

Selecting a category in the overview filters these sections to that category; selecting a
finding shows its explanation, recommended action and evidence.

## Adding a rule

1. Add the fact key to `facts.h` (type, unit, source in the comment).
2. Add the limit to `thresholds.h` with its source.
3. Add a `RuleInfo` row and the rule function in the right family file.
4. Add tests with synthetic facts for every boundary and for the unavailable case.
5. Add the row to the table below (a test fails if a rule id is missing here).

## Rules

| Rule id | Category | Checks | Decision | Source |
|---|---|---|---|---|
| `storage.smart.overall` | Storage | Drive SMART self-assessment | Failed = confirmed problem | The drive's own overall-health verdict (ATA SMART / NVMe) |
| `storage.nvme.critical-warning` | Storage | NVMe critical warning flags | Any of bits 0-5 set = confirmed problem | NVMe base spec, SMART / Health log (02h), Critical Warning |
| `storage.nvme.percentage-used` | Storage | NVMe endurance used | >= 80 % possible, >= 100 % confirmed (rated endurance consumed) | NVMe base spec, Percentage Used; 80 % is a heuristic early warning |
| `storage.nvme.available-spare` | Storage | NVMe spare capacity | Spare at or below the drive's threshold = confirmed problem | NVMe base spec, Available Spare / Available Spare Threshold |
| `storage.nvme.media-errors` | Storage | NVMe media and data integrity errors | > 0 = possible problem | NVMe base spec, Media and Data Integrity Errors counter |
| `storage.ata.reallocated-sectors` | Storage | Reallocated sectors | > 0 = possible problem | ATA SMART attribute 5; Backblaze drive statistics (heuristic) |
| `storage.ata.reported-uncorrectable` | Storage | Reported uncorrectable errors | > 0 = possible problem | ATA SMART attribute 187; Backblaze drive statistics (heuristic) |
| `storage.ata.pending-sectors` | Storage | Pending (unstable) sectors | > 0 = possible problem | ATA SMART attribute 197; Backblaze drive statistics (heuristic) |
| `storage.ata.offline-uncorrectable` | Storage | Offline uncorrectable sectors | > 0 = possible problem | ATA SMART attribute 198; Backblaze drive statistics (heuristic) |
| `storage.ata.crc-errors` | Storage | Interface CRC errors | > 0 = possible problem (cable or connector, not the media) | ATA SMART attribute 199 (heuristic) |
| `storage.ata.failing-attributes` | Storage | SMART attributes beyond their threshold | Any attribute at or below its own threshold = confirmed problem | ATA SMART: normalized value vs. the drive's threshold |
| `storage.ata.ssd-life` | Storage | SATA SSD life remaining | <= 20 % left possible, <= 1 % confirmed (rated endurance consumed) | Vendor wear attribute (Samsung 177, Intel 233, Crucial/Micron 202, Kingston 231); same early warning as NVMe |
| `storage.temperature` | Storage | Drive temperature | >= drive critical temp = confirmed; >= drive warning temp (or 60 C HDD / 70 C SSD) = possible | NVMe Identify (WCTEMP/CCTEMP); vendor data sheets for the fallback limits |
| `storage.health-data` | Storage | Drive health data | No health data readable for a drive = could not verify (never a problem by itself) | ATA SMART / NVMe health log access, as reported by the storage collector |
| `storage.volume.free-space` | Storage | Free space on a volume | < 10 % free = possible; < 1 GiB free = confirmed | Heuristic |
| `memory.commit` | Memory | Commit charge | >= 90 % of the commit limit = possible | Heuristic |
| `memory.speed-below-rated` | Memory | Memory speed vs. rated speed | Configured speed below the modules' rated speed = possible | SMBIOS type 17 (Speed vs. Configured Memory Speed) |
| `memory.diagnostic-errors` | Memory | Windows Memory Diagnostic result | > 0 bad pages, or a failed result, in the newest test = confirmed problem | MemoryDiagnostics-Results events 1101/1201 (pass), 1102/1202 (hardware errors) |
| `cpu.thermal-throttling` | Processor | Processor thermal throttling | `% Performance Limit` < 100 in at least half the samples = possible | Heuristic; Microsoft defines 100 % as not limited (Processor Information counters) |
| `gpu.pcie-link-width` | Graphics | Graphics card PCIe link width | Current width below the card's maximum = possible | PCIe link width from the device properties (SetupAPI) or NVML |
| `gpu.temperature` | Graphics | Graphics card temperature | >= vendor slowdown or shutdown limit = confirmed; >= vendor max operating temperature = possible | Limits reported by the GPU itself (NVML temperature thresholds); no built-in numbers |
| `gpu.throttling` | Graphics | Graphics card clock limits (throttling) | Thermal or hardware slowdown active = possible; power limit only = info | NVML clocks event reasons reported by the driver at the time of the check |
| `gpu.ecc-errors` | Graphics | Graphics memory ECC errors | Uncorrected > 0 = confirmed; corrected > 0 = info | NVML ECC counters (only on GPUs with ECC enabled) |
| `gpu.driver-age` | Graphics | Graphics driver age | >= 2 years old = possible | Driver package date from the device properties; age limit is a heuristic |
| `battery.wear` | Battery | Battery wear | wear = 1 - full / design; >= 20 % info, >= 40 % possible, >= 60 % confirmed | Battery's own reports; vendor service guidance (80 % rule) |
| `stability.whea` | Stability | Uncorrected hardware errors reported by Windows (WHEA) | > 0 = confirmed problem | Microsoft-Windows-WHEA-Logger events at Error or Critical level |
| `stability.whea-corrected` | Stability | Corrected hardware errors reported by Windows (WHEA) | >= 1 info, >= 10 possible | Microsoft-Windows-WHEA-Logger events at Warning level; count threshold is a heuristic |
| `stability.bugchecks` | Stability | Blue screens (bug checks) | >= 1 possible, >= 3 confirmed | BugCheck 1001 / Kernel-Power 41 with a stop code, one per restart; count threshold is a heuristic |
| `stability.unexpected-shutdowns` | Stability | Unexpected shutdowns | >= 1 possible, >= 3 confirmed | Kernel-Power 41 / EventLog 6008; count threshold is a heuristic |
| `stability.disk-errors` | Stability | Disk errors in the event log | > 0 = possible | Storage driver events 7, 11, 51, 129, 153 (docs/STABILITY.md) |
| `stability.filesystem-corruption` | Stability | File system corruption reports | > 0 = confirmed problem | NTFS events 55 and 98 |
| `stability.gpu-resets` | Stability | Graphics driver resets | >= 1 possible, >= 3 confirmed | Display event 4101 (TDR); count threshold is a heuristic |
| `stability.app-crashes` | Stability | Application crashes | >= 1 info | Application Error event 1000 |
| `stability.app-hangs` | Stability | Applications that stopped responding | >= 1 info | Application Hang event 1002 |
| `stability.reliability-index` | Stability | Reliability Monitor stability index | Shown for information only | Win32_ReliabilityStabilityMetrics (Windows' own 1-10 score) |
| `stability.correlation.disk-errors-and-drive-damage` | Stability | Disk errors that match drive-reported damage | Both present = confirmed problem | Two independent sources agreeing |
| `os.pending-reboot` | OS Integrity | Pending restart | Restart pending = possible (maintenance) | Windows servicing / Windows Update pending-restart markers |
| `os.component-store` | OS Integrity | Windows component store health | Corrupt = confirmed problem | Last DISM scan summary in CBS.log (results of a scan that already ran) |
| `security.defender` | Security | Microsoft Defender real-time protection | Off = possible; off while another antivirus is active = info | Windows Security status |
| `security.firewall` | Security | Windows Firewall | Any profile off = possible | Windows Firewall profile settings |
| `security.secure-boot` | Security | Secure Boot | Off = possible | UEFI Secure Boot state |
| `os.sfc-result` | OS Integrity | Last System File Checker result | Files it could not repair = possible; repaired files = info | sfc [SR] lines in CBS.log (a run that already happened) |
| `os.update-service` | OS Integrity | Windows Update service | Disabled = possible | wuauserv service start type |
| `os.update-age` | OS Integrity | Time since the last successful update | >= 60 days = possible | Heuristic; Windows Update history (monthly quality updates) |
| `os.activation` | OS Integrity | Windows activation | Shown for information only | Windows licensing status (SoftwareLicensingProduct) |
| `security.antivirus` | Security | Antivirus protection | No enabled antivirus = possible; enabled but out of date = possible | Windows Security Center product list (state decoding is not documented by Microsoft) |
| `security.defender-signatures` | Security | Microsoft Defender signature age | >= 7 days old while Defender is active = possible | Heuristic; Defender status (MSFT_MpComputerStatus) |
| `security.uac` | Security | User Account Control | Off or never notify = possible | UAC policy values (EnableLUA, ConsentPromptBehaviorAdmin) |
| `security.smb1` | Security | SMBv1 file sharing protocol | Enabled = possible | Microsoft has deprecated SMBv1 (WannaCry used it); optional feature state |
| `security.memory-integrity` | Security | Core isolation memory integrity | Off = information | Device Guard status (hypervisor-enforced code integrity) |
| `security.bitlocker` | Security | BitLocker on the Windows drive | Shown for information only | BitLocker status of the system drive |
| `config.power-plan` | Configuration | Power plan on mains power | Power saver while on mains power = possible | Microsoft power scheme GUIDs |
| `config.bios-age` | Configuration | Firmware age | >= 10 years = possible (maintenance); >= 5 years = information | Heuristic; SMBIOS BIOS release date |
| `config.startup-programs` | Configuration | Programs that start with Windows | >= 25 enabled = possible (bottleneck); fewer = information | Heuristic; Run / RunOnce keys, Startup folders, Task Scheduler logon tasks outside \\Microsoft\\, Task Manager's StartupApproved switches |
| `config.display-refresh` | Configuration | Display refresh rate | At least 2 Hz below the best mode at the same resolution = possible | EnumDisplaySettingsEx current mode and mode list |
| `config.graphics-settings` | Configuration | Game Mode, GPU scheduling and visual effects | Shown for information only | Registry (AutoGameModeEnabled, HwSchMode, VisualFXSetting) |
| `config.nvme-link` | Configuration | NVMe PCI Express link | Fewer lanes than the drive supports = possible; lower generation = information | Windows PCI driver link properties (DEVPKEY_PciDevice_*) |
| `devices.problem-code` | Configuration | Device Manager problem codes | Code Windows says means the device does not work = confirmed; incomplete or transient = possible; disabled by user or firmware = info | Microsoft, Device Manager error codes (CM_PROB_*); see `src/core/devices/problem_codes.cpp` |
| `devices.no-driver` | Configuration | Devices with no driver installed | Problem code 28 = possible problem | Microsoft, Device Manager error code 28 (CM_PROB_FAILED_INSTALL) |
| `devices.driver-age` | Configuration | Old vendor drivers for key device classes | >= 5 years old for network, storage, USB or chipset devices = possible; Microsoft inbox drivers and graphics (see the graphics checks) are not judged | Heuristic |
| `devices.driver-unsigned` | Configuration | Drivers Windows reports as unsigned | signed = false = possible problem | Win32_PnPSignedDriver.IsSigned |
| `devices.network-link` | Configuration | Wired network link speed and duplex | Negotiated speed below the fastest speed the driver offers, or half duplex = possible | MSFT_NetAdapter link state; the driver's own `*SpeedDuplex` setting list (Microsoft standardized INF keywords) |
| `devices.overall` | Configuration | Devices without problems | No device with a possible or confirmed problem code = ok; unreadable signatures = could not verify | CM_Get_DevNode_Status over every present device |
| `battery.present` | Battery | Battery presence | No battery = info ("No battery (desktop)") | SetupAPI battery device interface |
| `battery.cycle-count` | Battery | Battery charge cycles | >= 500 cycles info, >= 1000 possible | Cycle count reported by the battery; heuristic (vendors rate laptop batteries for about 300 to 1000 cycles; Apple documents 1000) |
| `power.cpu-max-state` | Configuration | Processor speed cap on mains power | Maximum processor state < 100 % on mains power = possible | Active power plan (`PowerReadACValueIndex`); a cap can be deliberate |
| `power.fast-startup` | Configuration | Fast Startup | On = info | `HiberbootEnabled` (Session Manager\Power) |
| `active.cpu.computation` | Processor | CPU computation errors under load (opt-in active test) | Any wrong result = confirmed; none = OK | Known answers compiled into the program; exact IEEE 754 and integer arithmetic (docs/ACTIVE-TESTS.md) |
| `active.cpu.clock` | Processor | CPU clock under sustained load (opt-in active test) | `% Performance Limit` < 100 in >= 50 % of samples and clock drop >= 10 % = possible; limited without a drop = info | Microsoft `% Performance Limit` counter; 50 % / 10 % are heuristics |
| `active.cpu.temperature` | Thermal | Temperature guard during the CPU load (opt-in active test) | Stopped at ACPI critical trip - 5 °C (or 90 °C without one) = possible; otherwise info; no sensor = could not verify | ACPI `_CRT` trip point (spec); 90 °C default is a heuristic |
| `active.memory.patterns` | Memory | Memory pattern mismatches, user space only (opt-in active test) | Any mismatch = confirmed; none = OK (info if cancelled) | Write-then-verify of walking ones/zeros, address-in-address and random patterns |
| `active.disk.read-speed` | Storage | Sequential read of a temp file against the disk's class (opt-in active test) | Below HDD 35 / SATA SSD 150 / NVMe 500 MB/s = possible; unknown class or file < 256 MB = info | SATA 6 Gb/s and PCIe link rates (spec), data-sheet ranges (vendor); floors are heuristics |
| `services.auto-stopped` | Stability | Automatic services stopped with an error | Automatic service, stopped, exit code not 0 or 1077, not trigger-start and not on the by-design list = possible; state alone is never judged | Service Control Manager (`QueryServiceStatusEx`, trigger and delayed-start info); `ERROR_SERVICE_NEVER_STARTED` (1077) |
| `services.crash-events` | Stability | Services that keep crashing or failing to start | >= 3 events (7031, 7034, 7000, 7009, 7023) for one service in 30 days = possible; 2 = information; folded into the missing-binary or auto-stopped finding when that one already explains the service | Heuristic; System log, provider Service Control Manager |
| `services.core-disabled` | Configuration | Core Windows services that are disabled | A service Microsoft lists as "don't disable" (Event Log, Cryptographic Services, Windows Time, Security Center, WMI, DHCP and DNS Client, Task Scheduler, User Profile, Group Policy, Update Orchestrator, Modules Installer, Update Medic) set to Disabled = possible | Microsoft Learn, Guidance on configuring system services |
| `services.missing-binary` | Configuration | Services whose program is missing | Outside the Windows folder, not disabled, executable not found by any lookup = possible | Service `ImagePath` resolved as CreateProcess does; `GetFileAttributes` |
| `services.overall` | Configuration | Services without problems | Nothing above flagged = ok; unreadable services or System log = could not verify | `EnumServicesStatusEx` |
| `network.error-counters` | Stability | Packet errors and discards on a network adapter | >= 100 errors and >= 0.1% of packets in error = possible; >= 1,000 discards and >= 5% of packets = possible; any smaller count = information | `GetIfTable2` (`InErrors`, `OutErrors`, `InDiscards`, `OutDiscards`); IEEE 802.3 clause 40.1.1 (bit error ratio 1e-10); the percentages are heuristic |
| `network.driver-resets` | Stability | Network adapters that keep resetting | >= 3 resets (NDIS 10400, Intel Wi-Fi 5002) of one adapter or driver in 30 days = possible; fewer = information; link losses are only counted, because unplugging a cable logs them too | Heuristic; System log (`Microsoft-Windows-NDIS`, Intel `Netwtw` and `e1d` drivers) |
| `network.wifi-signal` | Performance | Wi-Fi signal and link rate | Information only: one reading is not a diagnosis; quality 0-100 maps linearly to -100..-50 dBm | Native Wifi API (`WlanQueryInterface`); `WLAN_SIGNAL_QUALITY` documentation |
| `network.config` | Configuration | IP configuration of connected adapters | Information only: DHCP or fixed address, number of DNS servers (local and other), default gateway | `GetAdaptersAddresses` |
| `network.overall` | Configuration | Network adapters without problems | Nothing above flagged = ok; no physical adapter = information; unreadable adapters or System log = could not verify | `GetIfTable2`; System event log |
| `coverage.collector` | System | A check did not complete | Skipped, failed, cancelled or partial = could not verify | The diagnosis runner's own bookkeeping |
