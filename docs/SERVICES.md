# Services

`services` looks for Windows services that are broken or switched off in a way that hurts. It
is read-only and needs no administrator rights, driver or network access: the Service Control
Manager is opened with `SC_MANAGER_ENUMERATE_SERVICE` and each service with
`SERVICE_QUERY_CONFIG` only, so nothing here can start, stop, configure or delete a service. The
recommendations tell the user where to change something; the app never does.

## Layout

| Layer | Files | Role |
|---|---|---|
| Pure core (Linux-tested) | `src/core/services/` | `service_info` (snapshot types, the stopped-automatic check, the core list, ImagePath parsing), `service_events` (SCM event classification and grouping), `services_report` (components and labels) |
| Rules | `src/core/rules/services.cpp` | `services.auto-stopped`, `services.crash-events`, `services.core-disabled`, `services.missing-binary`, `services.overall` |
| Windows I/O | `src/platform/services.*`, `src/platform/eventlog.*` | `OpenSCManager`, `EnumServicesStatusEx`, `QueryServiceConfig`, `QueryServiceConfig2`, `GetFileAttributes`; the existing event log reader (`EvtQuery`) for the System log |
| Collector | `src/collectors/services_collector.*` | `Partial` when the log, the list or some services' settings could not be read |

The **Services** page (Health and security group) lists the roll-up and each service that needs
a look. `pchc_platform_probe --services` prints the same components and findings.

## What is read

- **List and status**: `EnumServicesStatusEx` (`SC_ENUM_PROCESS_INFO`, `SERVICE_WIN32`). Each entry
  already carries the `SERVICE_STATUS_PROCESS` that `QueryServiceStatusEx` returns (state, Win32
  exit code, service-specific exit code), so one call gives a consistent snapshot. Per-user
  service templates and instances (`CDPUserSvc_1a2b3`) are skipped: Windows creates them per
  sign-in.
- **Configuration**: `QueryServiceConfig` (start type, `ImagePath`), `QueryServiceConfig2` with
  `SERVICE_CONFIG_DELAYED_AUTO_START_INFO` and `SERVICE_CONFIG_TRIGGER_INFO`. A service that
  refuses to show its settings is counted ("services not readable") and not judged.
- **Events**: System log, provider *Service Control Manager*, last 30 days, ids 7031 and 7034
  (crashes: 7031 when a recovery action is set, 7034 when not), 7000, 7009 and 7023 (a service
  failed to start, timed out connecting, or stopped with an error). Names are the display names the
  log carries; 7009 carries the timeout in `param1` and the name in `param2`.

## Findings

| Rule | Verdict | Details |
|---|---|---|
| `services.auto-stopped` | possible | An **automatic** service that is **stopped** with a Win32 exit code that is not 0 and not 1077. State alone is never judged. |
| `services.crash-events` | possible from 3 events, information at 2 | Crashes and start failures are grouped **per service** over 30 days. A service with a single event is only counted in the roll-up. |
| `services.core-disabled` | possible | A service Microsoft lists as "don't disable" is set to Disabled. |
| `services.missing-binary` | possible | A service outside the Windows folder, not disabled, whose executable no lookup finds. |
| `services.overall` | ok / could not verify | Ok when nothing above was flagged; the unavailable reasons verbatim. |

### What a stopped automatic service must clear to be flagged

1. It is not a per-user instance and its configuration was readable.
2. It is not **trigger-start** (it starts and stops on demand by design).
3. Its exit code is not 0 (clean stop) and not **1077** (`ERROR_SERVICE_NEVER_STARTED`: Windows has
   not tried to start it since boot, which is a state, not a failure).
4. It is not on the by-design allowlist below.

Delayed-automatic services are judged like automatic ones; the allowlist covers the ones known to
stop themselves when their work is done. The allowlist is deliberately short and lives in
`exitsByDesign()` (`service_info.cpp`): `gupdate`, `edgeupdate`, `clr_optimization_v4.0.30319_32`,
`clr_optimization_v4.0.30319_64`, `sppsvc`, `MapsBroker`. Add a name only with evidence that the
service stops by design with an error code.

### Core services

The list is taken from Microsoft's *Guidance on configuring system services* (Windows IoT
Enterprise, "Don't disable"): Windows Event Log (`EventLog`), Cryptographic Services (`CryptSvc`),
Windows Time (`W32Time`), Security Center (`wscsvc`), Windows Management Instrumentation
(`Winmgmt`), DHCP Client (`Dhcp`), DNS Client (`Dnscache`), Task Scheduler (`Schedule`), User
Profile Service (`ProfSvc`), Group Policy Client (`gpsvc`), Update Orchestrator (`UsoSvc`), Windows
Modules Installer (`TrustedInstaller`) and Update Medic (`WaaSMedicSvc`).

Not in the list on purpose: **Windows Update (`wuauserv`)** is judged by `os.update-service` and is
never reported twice; services Microsoft marks "OK to disable" (BITS, Print Spooler, Themes...);
Windows Defender and its firewall service, which security software legitimately turns off (the OS
rules report the protection state).

### Missing programs

`ImagePath` is resolved the way `CreateProcess` does: a quoted path is taken as is; an unquoted path
is tried at each space (`C:\Program.exe`, `C:\Program Files\X\x.exe`, ...); `\SystemRoot\` and
`\??\` prefixes and `%VARS%` are expanded. A file counts as **missing** only when every lookup
fails with "file or path not found" (or an invalid name). Access denied, network paths and other
errors leave it *unknown*, never missing. A path under the Windows folder is Microsoft's and is not
judged. Disabled services are not reported.

## Limits

- Only services Windows lets a standard user query are judged; the roll-up says how many were not.
- The event window is the last 30 days and up to 5,000 records; the roll-up says when it was cut short.
- Windows logs the **display** name in service events, so an event is matched to a service by that
  name. An event for a name that no service has (a driver, an uninstalled service) still gets its own
  entry, with no service data.
- Event 7031/7034 counts are counts of *events*; a service that crashes in a loop is reported once with
  its count.
