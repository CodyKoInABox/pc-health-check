# System overview collector

`system.overview` is the first collector wired into the app. It answers "what machine is this"
and supplies facts to the rules engine. Everything is read-only, needs no administrator rights,
and makes no network access.

## Layout

| Layer | Files | Role |
|---|---|---|
| Pure core (Linux-tested) | `src/core/overview/` | `os_identity`, `machine_identity`, `hardware_summary` normalize raw data; `system_overview` builds the components and findings; `labels` names the keys for the UI |
| Windows I/O | `src/platform/sysinfo.*` | Thin reads: registry, SMBIOS, `GetLogicalProcessorInformationEx`, `GlobalMemoryStatusEx`, `GetFirmwareType`, TBS (`tbs.dll`, loaded at run time) |
| Collector | `src/collectors/system_overview_collector.*` | Calls the two above and reports `Partial` when some checks could not read their data |

`pchc_platform_probe --system` prints exactly what the app would show (works under Wine too).

## Components and facts

Component ids start with `system/`; the UI lists them on the **System** tab (and nowhere else).
Keys marked **rules** are read by the rules engine (`src/core/rules/facts.h`), which is why
Secure Boot sits on a Security component and BIOS age on a Configuration component: the rules
select facts by component category.

| Component (category) | Keys |
|---|---|
| Operating system (System) | `os.name`, `os.edition`, `os.version`, `os.build`, `os.install_date`, `os.last_boot`, `os.uptime` |
| Computer (System) | `computer.name`, `computer.manufacturer`, `computer.model`, `computer.chassis`, `board.manufacturer`, `board.model` |
| Firmware (Configuration) | `firmware.mode`, `bios.vendor`, `bios.version`, `bios.date`, `bios.age_years` (**rules**), `smbios.version` |
| Platform security (Security) | `security.secure_boot` (**rules**), `security.tpm_present`, `security.tpm_version` |
| Processor (Processor) | `cpu.name`, `cpu.vendor`, `cpu.identifier`, `cpu.nominal_mhz`, `cpu.max_mhz`, `cpu.sockets`, `cpu.cores`, `cpu.threads`, `cpu.hybrid_layout` (only on hybrid CPUs) |
| Memory (Memory) | `memory.installed_gib`, `memory.usable_gib`, `memory.available_gib`, `memory.load_pct`, `memory.slots_total`, `memory.slots_populated`, `memory.type`, `memory.speed`, `memory.ecc`, `memory.commit_pct` (**rules**), `memory.rated_mhz` (**rules**), `memory.configured_mhz` (**rules**) |

Every property names its source. A value that could not be read is `Unavailable{reason}` with
the reason shown in the UI and the report.

## Findings

Descriptive findings (`system.os`, `system.uptime`, `system.machine`, `system.firmware`,
`system.tpm`, `system.cpu`, `system.memory`) are *Info* (or *Ok* for a present TPM 2.0), or
*Unavailable* with the reasons when nothing could be read. They state facts and make no
judgement. Judgements come from the rules engine on the facts above: Secure Boot off
(`security.secure-boot`), firmware age (`config.bios-age`), memory below its rated speed
(`memory.speed-below-rated`) and commit pressure (`memory.commit`). The overview therefore does
not emit its own Secure Boot or BIOS-age finding.

## Honesty rules this collector follows

- **OEM placeholders** ("To Be Filled By O.E.M.", "Default string"...) are not data. They are
  skipped, and if nothing real is left the field is unavailable with that explanation.
- **Two sources, in order**: SMBIOS first, then the registry copy Windows makes of it at boot.
  The source used is shown per property.
- **Windows 11** is recognised by build number (22000 or later) because `ProductName` still says
  "Windows 10" on many installs.
- **Uptime** comes from `GetTickCount64`. With Fast Startup it can run past a shutdown; the
  finding says so. Last boot is `now - uptime`, shown in UTC.
- **BIOS age** is computed only when the firmware date parses, is not in the future and the
  system clock is after 2020; otherwise it is unavailable with the reason.
- **Secure Boot** on a legacy-BIOS machine is "not applicable", never "off". On UEFI it comes from
  `HKLM\SYSTEM\CurrentControlSet\Control\SecureBoot\State`; when Windows publishes nothing it is
  unavailable. **TPM**: "no TPM" is a valid answer from TBS; a failing TBS is unavailable.
- **Memory**: "installed" is the sum of SMBIOS module sizes and becomes unavailable if any slot
  does not say whether it is populated. `cpu.max_mhz` is SMBIOS type 4 Max Speed, which many boards fill with the
  socket's limit (8300 MHz on a real Z370 with a 5 GHz i9-9900K), so it is labelled as the
  firmware's figure, not the chip's. `rated_mhz` / `configured_mhz` are the slowest populated
  module's figures (values are SMBIOS MT/s) and are unavailable unless every populated module
  reports them.
- **Not collected on purpose**: serial numbers and the machine UUID (identifying, and not needed
  for a health check).

## Not covered here (later roadmap PRs)

Per-DIMM detail, CPU clocks and throttling (CPU/memory collectors), pending-restart, component
store health, Defender/firewall state and power plan (OS and security collectors).
