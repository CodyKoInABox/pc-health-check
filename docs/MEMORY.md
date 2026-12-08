# Memory collector

`memory` describes the installed memory and how Windows uses it. It is read-only, needs no
administrator rights or driver, makes no network access, and runs no memory test itself (the
opt-in pattern test is a later roadmap item).

## Layout

| Layer | Files | Role |
|---|---|---|
| Pure core (Linux-tested) | `src/core/memory/` | `channels` infers the likely channel layout from slot names; `pagefile` decodes `PagingFiles`; `diagnostics` picks the newest Windows Memory Diagnostic run; `memory_report` builds components and findings |
| Windows I/O | `src/platform/memory.*` | SMBIOS (`readSmbios`), `GetPhysicallyInstalledSystemMemory`, `GetPerformanceInfo`, the `PagingFiles` registry value, WMI `Win32_PageFileUsage`, the System event log through `readEvents` |
| Collector | `src/collectors/memory_collector.*` | Calls the two above; `Partial` when modules, commit, page file usage or test results were unavailable |

`pchc_platform_probe --memory` prints exactly what the app shows; `--smoke` includes memory checks.

## Components and facts

The UI lists `memory/...` components on the **Memory** tab. The system overview keeps its memory
summary (installed, usable, type, speed, commit %) on the System tab and owns the rule facts
`memory.commit_pct`, `memory.rated_mhz` and `memory.configured_mhz`; this collector never repeats
them, so those rules run once.

| Component | Keys | Source |
|---|---|---|
| Module *slot* (one per populated module) | `memory.module_slot`, `memory.module_manufacturer`, `memory.module_part_number`, `memory.module_size_gib`, `memory.module_type`, `memory.module_form_factor`, `memory.module_rated_mts`, `memory.module_configured_mts`, `memory.module_rank`, `memory.module_voltage_mv`, `memory.module_ecc` | SMBIOS type 17 |
| Memory layout | `memory.modules_installed`, `memory.slots_total`, `memory.empty_slots`, `memory.channel_layout` (likely), `memory.modules_matched` | SMBIOS type 16/17 |
| Commit and page file | `memory.commit_used_gib`, `memory.commit_limit_gib`, `memory.commit_peak_gib`, `memory.commit_peak_pct`, `memory.hardware_reserved_mib`, `memory.pagefile_config`, `memory.pagefile_usage` | `GetPerformanceInfo`, `GetPhysicallyInstalledSystemMemory`, registry, WMI |
| Windows Memory Diagnostic | `memory.diagnostic_errors` (**rules**), `memory.diagnostic_last_run` (**rules**, evidence), `memory.diagnostic_untested_pages` | System log, provider `Microsoft-Windows-MemoryDiagnostics-Results` |

## Findings and honesty

- **Channel layout** (`memory.channels`) is a heuristic and always says *likely*. SMBIOS has
  no channel field, so the channel comes from slot names (`ChannelA-DIMM0`, `DIMM_A1`,
  `DDR4_A1`, `P0 CHANNEL A`, with controller/socket prefixes). Names like `DIMM1` identify
  nothing, and soldered memory (LPDDR, "Row of chips") has channels SMBIOS does not describe.
  Both cases are Unavailable with the reason. Single-channel operation with free slots is a
  *possible* bottleneck. Other layouts are Info.
- **Mixed modules** (`memory.mixed-modules`, Info): different part numbers, sizes or rated speeds.
- **Kit speed** (`memory.xmp-speed`, Possible, bottleneck and misconfiguration): every populated
  module's part number names a kit speed (Kingston HyperX/FURY, G.Skill, Corsair, Crucial
  Ballistix and TeamGroup schemes, `core/memory/part_number.h`) above the speed it runs at. SMBIOS
  only reports the JEDEC speed, so this is how an XMP / EXPO profile that is off shows up. It is
  read from a name, hence a heuristic; one module that cannot be decoded means no claim.
- **Commit peak** (`memory.commit-peak`, Possible): a peak of 90 % or more of the commit limit
  since startup. This is the same heuristic threshold as `memory.commit` (`kCommitPctPossible`).
  A peak above the current limit (it can reach 113 %) is real: Windows grew a system-managed page
  file to make room and shrank it again, so the title then says the limit was reached.
- **No page file** (`memory.no-pagefile`, Possible, misconfiguration): the commit limit then
  equals RAM, and Windows cannot write most crash dump types.
- **Small fixed page file** (`memory.pagefile-small`, Possible, misconfiguration): every page
  file has a custom size and their maximums add up to less than 1/8 of the RAM
  (`kPageFileRamFractionPossible`, heuristic). The commit limit then stays close to RAM and a
  kernel crash dump probably does not fit. System-managed and automatic page files are not
  judged, because Windows grows them as needed.
- **Hardware reserved** (`memory.hardware-reserved`, Info): at least 1 GiB of installed memory
  that Windows cannot use, usually integrated graphics or firmware (display-only heuristic,
  `kHardwareReservedInfoBytes`).
- **Windows Memory Diagnostic** (rule `memory.diagnostic-errors`): the newest run decides.
  1201/1101 mean a pass, and 1202/1102 mean hardware errors, with `NumBadPages` and
  `NumPagesUnTested` from the detail event. A failed run whose detail event is missing still
  counts as at least one bad page. With no run in the log, the fact is Unavailable ("the test has
  not been run, or the log no longer holds it"), so the rule reports *could not verify*.
- Values the system does not track are never shown as 0. Examples: a commit peak below the
  current charge, a page file without a size, an SMBIOS table without memory devices.
- SPD EEPROM contents (timings, manufacturing date) need SMBus access from ring 0 and are not
  read. Corrected memory errors (WHEA) are reported by the stability collector.
