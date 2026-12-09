# PC Health Check: Architecture

A portable, single-file Windows program that runs a deep, **read-only** check-up of a PC
(hardware health, wear, stability history, OS integrity, configuration, bottlenecks) and
shows it in a compact, slightly old-school Windows 7-era utility UI (CPU-Z, HWiNFO,
CrystalDiskInfo 8: themed native controls, Segoe UI, dense tables). Reports can be exported and compared later.

Guiding rules, in priority order:

1. **Never invent data.** Every value carries its source. A value we could not read is an
   explicit `Unavailable{reason}`, never a guess, a default, or a blank.
2. **Never change the machine.** No settings, repairs, driver installs or registry writes.
   Heavy tests (benchmarks, stress) are opt-in and labeled.
3. **Depth with honesty.** Use the deepest *safe* interface available (SMART/NVMe logs,
   event log, firmware tables, vendor GPU libraries) and say plainly what needed admin
   rights or a driver we chose not to ship.
4. **Small, fast, portable.** One exe, no installer, no runtime, no internet, no account.

---

## 1. Stack decision

**Native C++20 + raw Win32 API + Common Controls, built with CMake.** Release builds come
from MSVC (Visual Studio 2022); the same tree cross-compiles from Linux with mingw-w64.

| Option | Exe / runtime | Native look | Hardware access | Verdict |
|---|---|---|---|---|
| **C++ Win32 (chosen)** | ~0.2–1 MB, static CRT, no runtime | Native: the themed Common Controls *are* the Windows 7 look | Direct: `DeviceIoControl`, SetupAPI, EvtQuery, COM/WMI, firmware tables, `LoadLibrary` of vendor DLLs | Best fit for every constraint |
| C# WinForms, .NET Framework 4.8 | ~1–3 MB, but depends on the installed framework; P/Invoke for every IOCTL | Good (WinForms wraps the same controls) | Through P/Invoke marshalling; WMI is easy | Faster UI work, but heavier start-up, struct marshalling for SMART/NVMe is error prone, and Defender heuristics flag more often |
| C# .NET 8 self-contained / NativeAOT | 15–70 MB, or AOT with limited WinForms support | OK | P/Invoke | Too big; WinForms + AOT is not supported |
| Rust + windows-rs / Delphi / Qt | Fine / fine / 10+ MB | Varies; Qt is not native classic | Good | Rust is viable but slows Win32 UI work; Qt fights the look |

Why it wins: the Windows 7-era look is *free* and authentic (it is the real, themed control
set, not an imitation); every deep interface is a C API; the result is a tiny static exe that starts
instantly; and the user can build it from VS2022 with **Open Folder → CMakePresets** while
CI/the dev box cross-compile it.

### Toolchains

- **MSVC 2022** (`msvc` preset): canonical release build. Static CRT (`/MT`),
  `/DEPENDENTLOADFLAG:0x800` so static imports resolve from System32 only.
- **mingw-w64** (`mingw-release` preset): cross build from Linux, `-static`, stripped.
  Imports only system DLLs (msvcrt, kernel32, user32, comctl32, uxtheme...).
- **Host tests** (`host-tests` preset): the portable core (model, rules, exporters) builds
  with any C++20 compiler and is unit-tested on Linux and Windows.

The portable core must not include `<windows.h>`. That boundary keeps the analysis logic
testable without Windows and stops OS types from leaking into the model.

---

## 2. Module layout

```
src/
  core/            portable C++ (no Windows headers)
    model.*          Value / Property / Component / Finding / Report
    collector.h      Collector interface, CollectContext, CollectorOutput
    runner.*         runs collectors, merges outputs, weighted progress, cancel
    rules/           facts -> findings (pure functions, unit tested; see docs/RULES.md)
    events/          event XML, classification, incidents, dump headers (docs/STABILITY.md)
    summary.*        findings -> By category page sections, category headlines, details text
    dashboard/       Overview page rows: specs with a status per part (docs/OVERVIEW.md)
    guide/           plain-language wording, Health summary verdict and page (docs/HEALTH.md),
                     What you can do tips from a rule table (docs/RECOMMENDATIONS.md)
    export/          JSON (schema-versioned), HTML (self-contained), text
    compare/         read a saved JSON report, diff two reports, export the diff (docs/COMPARE.md)
    result.h         Result<T>: a value or the reason it is unavailable
    text.*           UTF-8/UTF-16, hex, parsing helpers
    smbios.*         SMBIOS table parser + typed views (pure, tested on blobs)
    registry_data.*  REG_* payload decoding
    cim.*            CIM datetime, WBEM error text
  platform/        thin RAII wrappers (see docs/PLATFORM.md): handles, COM, WMI,
                   registry, firmware tables, error text, System32-only DLL loading;
                   SetupAPI, event log and PDH join in the collector PRs
  collectors/      one folder per source family (system, cpu, memory, storage,
                   gpu, battery, events, devices, os, security, config, active/)
  ui/              Win32 windows: main window, navigation tree, list views, dialogs
  app/             wWinMain, manifest, resources, elevation relaunch
tests/             host unit tests (+ fixtures: captured SMART pages, event XML)
docs/              architecture, platform helpers, building, rule catalogue
tools/             developer tools (platform probe + Windows smoke test)
.github/workflows/ CI workflow: MSVC build + tests, mingw cross build
```

Data flow:

```
 collectors (Windows APIs)          core (portable)                         ui / export
 ------------------------    ------------------------------------    ---------------------
 storage.smart  ─┐
 events.system  ─┼─> CollectorOutput ─> runner merge ─> Report ──> rules ──> Findings ──> tabs, overview
 gpu.nvml       ─┘    (facts + own        (+ CollectorRun per          (pure)              HTML / JSON / text
                       findings)            collector)                                   compare(old.json)
```

Collectors may emit findings directly when the judgement is intrinsic to the source
(e.g. "SMART overall status: FAILED" from the drive itself). Interpretive judgements
(thresholds, trends, cross-source correlation such as "disk errors in the event log +
reallocated sectors on the same disk") live in `core/rules` so they are testable on fixtures
and documented in one place (`docs/RULES.md`).

---

## 3. Data model (`src/core/model.h`)

- `Value = variant<Unavailable{reason}, bool, int64, double, wstring>`: typed so exports
  and report comparison work numerically; unavailability is a first-class value.
- `Property {key, value, unit, source}`: `source` names the interface, e.g.
  `NVMe SMART/Health log (LID 02h)` or `SMBIOS type 17`.
- `Component {id, category, name, properties}`: a disk, a GPU, the OS install, a battery.
- `Finding {ruleId, category, status, tags, subject, title, explanation, recommendation, evidence[]}`.
- `Status`: `Ok`, `Info`, `Unavailable`, `Possible`, `Confirmed`. These separate
  *confirmed problems*, *possible problems* and *unverified items*, as the brief asks.
- `Tag` set: `Wear`, `Maintenance`, `Bottleneck`, `Misconfiguration`, `Security`, which
  answer "what shows wear?" or "what needs maintenance?" without more statuses.
- `CollectorRun {id, name, outcome, durationMs, message}`: the report always says what
  ran, what was skipped (and why) and what failed.
- `Report {schemaVersion, toolVersion, timestamps, elevated, components, findings, runs}`.

**Health overview without fake scores.** Each category shows its worst status and
counts (`2 problems · 1 possible · 3 not verified`). There is no invented "87/100" number.
If we add a numeric indicator later, it will be a documented, reproducible function of
the findings.

---

## 4. Threading and progress

- The UI thread only pumps messages and paints.
- **Start Diagnosis** launches one worker thread that runs `runDiagnosis(collectors,
  options, cancelFlag, progressFn)`, a synchronous, testable function.
- The worker initializes COM (MTA) for WMI and vendor APIs.
- Threads and locks are thin Win32 wrappers (`platform/thread.h`: `CreateThread`, SRW
  locks). With static libstdc++, `std::thread` drags in `system_error`, locales and
  iostreams, about 1 MB.
- Progress is coalesced: the worker writes the latest `ProgressUpdate` into a
  mutex-guarded slot and posts `WM_APP_PROGRESS` only if none is pending. The UI never
  falls behind, and no heap payloads travel through the message queue.
- Overall progress is weighted by `CollectorInfo::weight`, and collectors report
  sub-progress within their own slice.
- Cancel sets an atomic flag. Collectors poll it between steps. The current collector
  is recorded as `Cancelled` and the partial report stays usable.
- Each collector runs inside a try/catch boundary. An exception becomes `Failed` with a
  message, and the scan continues.
- Later we may run independent slow collectors in parallel (WMI, event log). The model
  already allows it, because each collector writes only to its own output.

---

## 5. Elevation

- Manifest: `asInvoker`. The program always starts as a normal user and works with
  reduced data.
- Admin rights are detected with `GetTokenInformation(TokenElevation)` and shown in the
  status bar. **Tools → Restart as Administrator** relaunches through
  `ShellExecuteEx("runas")` (UAC prompt), and only when the user asks.
- Collectors declare `Access::{User, PrefersAdmin, RequiresAdmin}`. Without elevation,
  `RequiresAdmin` collectors are recorded as `Skipped: needs administrator rights`, so
  the report lists exactly what elevation would add.

Typical admin-only data: ATA SMART / NVMe logs on most systems, the Security event log,
`MSFT_StorageReliabilityCounter`, DISM CheckHealth, BitLocker status, `Win32_Tpm` details.

---

## 6. Diagnostic sources (planned) and honest limits

| Area | Interfaces (read-only) | Notes |
|---|---|---|
| System | `RtlGetVersion`, registry (build/UBR/edition), SMBIOS via `GetSystemFirmwareTable('RSMB')`, `GetTickCount64`, firmware type | No admin |
| CPU | CPUID, `GetLogicalProcessorInformationEx`, `CallNtPowerInformation`, PDH `Processor Information\% Processor Performance / % Performance Limit`, active power scheme | Throttling evidence from the performance-limit counters |
| CPU temperature | ACPI `MSAcpi_ThermalZoneTemperature` (labeled *ACPI thermal zone*, **not** die temperature; often absent) | **Die temps need ring-0 MSR access.** WinRing0 is on Microsoft's vulnerable-driver blocklist and is flagged by Defender (CVE-2020-14979). PawnIO is signed but must be *installed*, which breaks "portable, no install". v1 ships **no driver** and reports CPU die temperature as *Unavailable (requires a kernel driver)*. Possible later: read sensors from an already-running HWiNFO/LibreHardwareMonitor shared memory, clearly labeled as an external source. |
| Memory | `GlobalMemoryStatusEx`, SMBIOS type 16/17 (size, speed, configured speed, part number, slot), commit/pagefile, MemoryDiagnostics-Results events, WHEA memory errors | SPD EEPROM needs SMBus (ring 0): *Unavailable*. Channel config inferred from SMBIOS locators is reported as *possible*. |
| Storage health | `IOCTL_STORAGE_QUERY_PROPERTY` (device/adapter descriptors, `StorageDeviceTemperatureProperty`, NVMe health log via `StorageAdapterProtocolSpecificProperty`), ATA SMART (`SMART_RCV_DRIVE_DATA` / `IOCTL_ATA_PASS_THROUGH`) attributes + thresholds, SAT passthrough for USB bridges (read-only commands), `MSFT_StorageReliabilityCounter`, `MSFT_PhysicalDisk` health/operational status | Wear %, power-on hours, unsafe shutdowns, media errors, reallocated/pending sectors, temperature history. Unknown vendor attributes are shown raw, never interpreted. |
| Storage config | Volumes, free space, file system, TRIM (`fsutil`-equivalent query), partition alignment, BitLocker state | |
| Stability | `EvtQuery`: WHEA-Logger, Kernel-Power 41, BugCheck 1001, unexpected shutdown 6008, storage 7/11/51/129/153, Ntfs 55/98, Display 4101 (TDR), Application Error 1000 / Hang 1002; minidump index (header parse only); Reliability Monitor index (`Win32_ReliabilityStabilityMetrics`). See [STABILITY.md](STABILITY.md). | Grouped, counted, dated; one restart counts once. 30-day counts, 90-day history. |
| Devices / drivers | SetupAPI + `CM_Get_DevNode_Status` problem codes, driver date/version/signer | Yellow-bang devices with plain explanations |
| GPU | DXGI adapters (VRAM, driver), `D3DKMT` adapter info; **NVML** (`nvml.dll`, temps, clocks, throttle reasons, PCIe link) / NVAPI; **AMD ADLX/ADL**; Intel via DXGI/IGCL when available | Vendor DLLs `LoadLibrary`'d from System32 only; absent DLL means *Unavailable*. |
| Battery | `IOCTL_BATTERY_QUERY_INFORMATION` (design vs full-charge capacity, cycle count, chemistry), `IOCTL_BATTERY_QUERY_STATUS` | Wear = 1 − full/design, from the battery's own reports |
| OS integrity | Pending reboot keys, CBS/DISM CheckHealth (read-only `DismCheckImageHealth` without repair, admin), last CBS.log results, Windows Update history (WUA COM `QueryHistory`), system file signature spot checks | `sfc /verifyonly` takes minutes: offered only as an opt-in *active* check |
| Security | Defender status (`MSFT_MpComputerStatus`), firewall profiles, Secure Boot, TPM (`Tbsi_GetDeviceInfo`), VBS/HVCI (`Win32_DeviceGuard`), UAC level, BitLocker | Reported, never changed |
| Configuration / performance | Power plan, startup programs (Run keys, Startup folders, scheduled tasks), services in odd states, pagefile, low disk space, outdated BIOS age, PCIe link width/speed below capability, RAM below rated speed (XMP/EXPO off), adapter errors (`GetIfTable2`) | Bottlenecks are *possible* unless directly measured |
| Active (opt-in) | Disk sequential/random read (reads existing data; no writes), memory pattern test on free RAM, short CPU load with throttle/temperature watch | Labeled **Active test**, never part of the default scan, cancellable |

---

## 7. UI

Visual direction: a **Windows 7-era utility** (CPU-Z, HWiNFO, CrystalDiskInfo 8, the Win7
Explorer details view). Compact and dense, native controls, no cards, heavy rounding,
web-style flat design or flashy gradients.

- **Main window**: a menu (File, View, Tools, Help), a header strip, a **navigation tree** on
  the left and the selected page on the right (dense report-style list views), a bottom bar
  with **Start Diagnosis**, Cancel and a progress bar, and a status bar (current step ·
  User/Administrator · version).
- **Navigation**: a tree in the Explorer style of Windows 7 (Results: Health summary, What you can do, Overview,
  By category, All findings, Scan log; This computer: System, Processor, Memory, Hardware, Storage, GPU, Power, Devices;
  Health and security: Stability, Windows & Security, Configuration, Services). With many pages a tab
  strip overflows into scroll arrows at the default width; a tree scales to more pages, lists
  them all at once and gets arrow keys, Home/End and type-ahead from the control. Keyboard:
  **Ctrl+Tab / Ctrl+Shift+Tab** (or Ctrl+PgDn / Ctrl+PgUp) step through the pages in tree
  order, **F6** switches between the tree and the page, **Tab / Shift+Tab** move between the
  panes and buttons. A new page needs an entry in `kTabTitles` and in `kNavGroupOf`
  (`ui/main_window.cpp`); a `static_assert` fails the build if one is missing.
- **Health summary**: the verdict in words, top issues, what is healthy and what could not
  be checked, in everyday language; see `docs/HEALTH.md`.
- **What you can do**: manual tips picked from the findings by a rule table, each with why,
  steps, benefit and difficulty; the app never applies them. See `docs/RECOMMENDATIONS.md`.
- **By category** (the former Summary tab): left, a category overview (one row per category, counts only) that
  filters the list on the right; right, the findings regrouped as Problems, Needs attention,
  Wear, Recommended actions, Could not verify and Working fine; below, the selected
  item's explanation, recommended action and evidence (shared with the All findings page).
  Selecting a section header explains which findings it holds. Every section is a plain
  regrouping of findings (`core/summary`); see `docs/RULES.md`.
- **Header strip**: one headline with the overall state ("3 possible problems found",
  "Diagnosis in progress...") and four counters (problems, possible, not verified, OK).
  It only restates finding counts: there is no invented score.
- **Status indicators**: small round icons, green (OK), yellow (possible), red (confirmed
  problem), gray (not verified / not checked) and blue (plain info). Each has a glyph (check,
  `!`, x, `...`, `i`) so colour is never the only signal. They are drawn at run time at the
  current DPI (`ui/status_icons`) and shown in the Summary, Findings and Log lists.
- **Themed controls**: the manifest requests Common Controls 6, so tabs, buttons, the
  smooth progress bar and the header pick up the user's Windows theme (Aero on Windows 7,
  the current theme on Windows 10/11). List views use `SetWindowTheme(L"Explorer")` for
  the hover and selection highlight, full-row select and light grid lines. If the user
  turns themes off, Windows falls back to the classic controls by itself.
- **Font**: the user's message font from `SPI_GETNONCLIENTMETRICS` (Segoe UI 9 pt on
  Vista and later), never a hard-coded face.
- **No saved settings**: the window size, position and selected page are not remembered
  between runs. The program promises not to change the PC, and persisting them would mean
  writing to the registry or next to the exe; a portable tool that leaves no trace is worth
  more than a remembered window size. The default size fits the monitor's work area at any
  DPI, and maximizing is one click.
- **Wording**: one vocabulary in the UI and in every export: *Problem* (confirmed), *Possible
  problem*, *Could not verify* (unavailable data, with its reason) and *OK*. Category counts
  are formatted by `categoryHeadline` for both the Summary tab and the text report; the HTML
  report uses the same headings and column names.
- **DPI**: per-monitor v2 (manifest `true/pm` + `PerMonitorV2`). Fonts, layout, list
  columns and the status icons are rescaled on `WM_DPICHANGED`. The per-monitor APIs are
  looked up at run time (`platform/dpi`), so older Windows keeps working at system DPI.
  Windows older than 10 1703 get per-monitor v1 (`EnableNonClientDpiScaling` at `WM_NCCREATE`).
  The initial window (and the Compare window) is shrunk and moved into the work area of its
  monitor (`core/window_fit`, tested), because the scaled default size is wider than a
  1920 px monitor at 192 DPI. Icons are real multi-size frames (`app.ico`) or drawn at the
  current size (`ui/status_icons`), never stretched bitmaps. To check the UI at another DPI
  under Wine: `tools/wine-screenshot.sh <exe> out.png --dpi 144 --run` (sets `LogPixels` in the
  private `WINEPREFIX`, runs a diagnosis and takes a screenshot).
- Every finding opens a details pane: explanation, recommendation, evidence with sources.

## 8. Reports

- **JSON** (`schemaVersion`): the full report, for archiving and **comparison** (wear
  deltas, new event-log errors, capacity loss between runs).
- **HTML**: one self-contained file with inline CSS (no scripts, no network), in the
  app's Windows 7-era utility style, printable.
- **Text**: for clipboard/forums.
- Written only to a path the user picks. No telemetry, no network calls.
- Layout, stability rules and field list: [REPORT-FORMAT.md](REPORT-FORMAT.md).
- Exporters live in `src/core/export/` (portable, unit tested); the Save dialog in
  `src/ui/report_save.cpp`.

### Privacy in reports

Reports are meant to be shared, so they carry no more identifying data than a diagnosis needs:

- Device serial numbers (drives now; others as collectors arrive) are masked to their last four
  characters (`core/storage/identity.h`), enough to tell two identical drives apart.
- Components are matched across reports by ids derived from model + serial with a one-way hash,
  never by the raw serial.
- Device instance ids (which can embed serial numbers) are only hashed into component ids;
  Bluetooth device names the owner chose and the device-address part of Bluetooth hardware
  ids are masked (`core/devices/device_info.h`).
- The computer name is kept (it names the report); no user names, IP or MAC addresses, product
  keys or file contents are collected.

## 9. Safety guarantees (enforced in review)

- No API calls that write system state: no `Set*` configuration APIs, no registry writes,
  no service control, no `DISM /RestoreHealth`, no `sfc /scannow`, no driver install.
- SMART/NVMe: only identify/read-log/read-data commands. Passthrough opcodes are
  allow-listed in one function with tests. For ATA this is `core/storage/ata.h`: the
  `AtaReadCommand` enum (IDENTIFY, SMART READ DATA, READ THRESHOLDS, RETURN STATUS) is the
  only input to the task-file and SAT CDB builders, so no write, SMART ENABLE/DISABLE,
  self-test or vendor-specific command can be expressed. Windows requires a read/write
  handle for the ATA/SCSI pass-through IOCTLs; that handle is opened only for those
  commands, and SMART that is turned off is reported, never turned on.
- Active tests are a separate collector intensity (`Intensity::Active`). They are only
  listed in an explicit opt-in dialog and the report marks they ran.
- Vendor DLLs load only from System32 (`SetDefaultDllDirectories`), so DLL planting
  cannot hijack the portable exe.

## 10. Build and distribution

- One static x64 exe, `pc-health-check.exe`. **Size budget: under 1.5 MB** for the full
  feature set (the scaffold is ~20 KB).
- Windows 10 1607+ and Windows 11 (x64). Windows 7/8.1 are not targeted.
- Unsigned at first. Signing and a SHA-256 next to each release reduce SmartScreen
  friction.
- See `docs/BUILDING.md` for commands and `.github/workflows/build.yml` for CI.

---

## 11. PR roadmap

Each PR is one concern, builds on both toolchains and keeps host tests green.

1. **Architecture + build scaffold + core model** (this PR): CMake/presets, mingw
   toolchain, manifest, version resource, model + collector interface, host tests, CI example.
2. **Main window skeleton**: menu, tabs, list views, Start/Cancel, progress bar,
   status bar, worker thread + `runDiagnosis` runner (with tests), admin detection and
   *Restart as Administrator*.
3. **Report exporters**: JSON (schema v1) + HTML + text, File → Save; golden-file tests.
4. **Platform layer** (done, see `docs/PLATFORM.md`): RAII handles, COM/WMI client,
   registry, firmware tables (SMBIOS parser + tests), error formatting, dynamic DLL loader.
5. **System overview collector** (done, see `docs/SYSTEM_OVERVIEW.md`): OS/build/edition/uptime,
   board/BIOS/age, firmware mode, Secure Boot, TPM, CPU and memory summary, machine name.
6. **Rules engine + Summary tab** (done, see `docs/RULES.md`): fact schema, storage, memory,
   battery, stability, OS, security and configuration rules, cross-source correlation, run
   coverage, thresholds in one table, Summary sections and details pane.
7. **CPU collector** (done, see `docs/CPU.md`): CPUID/topology/caches/clocks, power plan,
   throttling counters, microcode, ACPI zones, Processor tab.
8. **Memory collector** (done, see `docs/MEMORY.md`): per-module SMBIOS 17, likely channel
   layout, commit/page file/hardware-reserved, Windows Memory Diagnostic results, Memory tab.
9. **Storage I** (done): enumeration, descriptors, NVMe health log and Identify,
   temperatures, volumes/free space, device TRIM support. ATA/USB health plugs in as another
   optional member of `storage::DiskSnapshot`.
10. **Storage II** (done): ATA SMART attributes/thresholds/status for SATA drives, USB
    SAT passthrough (best effort). Reliability counters (`MSFT_StorageReliabilityCounter`)
    are not read yet.
11. **Stability** (done, see `docs/STABILITY.md`): event-log collector, minidump index,
    Reliability Monitor, Stability tab event list.
12. **Devices & drivers** (done, see `docs/DEVICES.md`): SetupAPI/CfgMgr32 problem codes in
    plain language, driver age and signing, network link speed/duplex, Devices tab.
13. **GPU** (done, see `docs/GPU.md`): DXGI adapters and VRAM use, SetupAPI driver and PCIe
    link, NVML sensors (dynamically loaded), GPU tab. AMD ADLX/ADL sensors still to do.
14. **Battery & power** (done, see `docs/POWER.md`): battery class IOCTLs (capacity, wear, cycles,
    state), processor limits of the active plan, Fast Startup, sleep states, Power tab.
15. **OS integrity & security** (done, see `docs/OS_SECURITY.md`): pending restart, CBS.log
    sfc/DISM results, Windows Update history, Security Center and Defender, firewall, UAC,
    core isolation, SMBv1, BitLocker, activation, restore points, Windows & Security tab.
16. **Configuration & bottlenecks** (done, see `docs/CONFIG.md`): startup programs (Run
    keys, Startup folders, logon tasks), display refresh rate and scaling, Game Mode / GPU
    scheduling / visual effects, NVMe PCIe links, very old firmware, small fixed page file,
    Bottlenecks summary section, Configuration tab. Services (`docs/SERVICES.md`) and network
    adapter errors (`docs/NETWORK.md`) have their own collectors.
17. **Compare reports** (done): File > Open / Compare, a Compare window, HTML/text export and
    `--compare a.json b.json --out diff.html`; see [COMPARE.md](COMPARE.md).
18. **Opt-in active tests** (done, see `docs/ACTIVE-TESTS.md`): Tools > Active Tests window
    with CPU sustained load (known-answer workload, clock and throttle watch, temperature guard),
    user-space memory pattern test and read-only disk speed test (temp file only). GPU stress: TODO.
19. **Uptime & lifetime** (done, see `docs/LIFETIME.md`): kernel uptime vs last real power-on
    (Fast Startup), awake hours and starts rebuilt from the System log, device install dates,
    monitor EDID date, GPU on-time as a labeled estimate, Uptime & lifetime page.
20. **Polish**: status icon set and app icon, per-monitor DPI v2, keyboard navigation,
    visual-styles toggle, Wine smoke test in CI, release packaging.
