# Windows integrity and security

The collector `src/collectors/os_security_collector.cpp` (id `os.security`) reports how
Windows is maintained and protected. It is strictly read-only. It reads results of things
that already ran and never starts `sfc`, DISM or any repair, scan or update. Registry keys
are opened with `KEY_READ`, files are opened for reading with full sharing, WMI is used for
`SELECT` queries only, and COM objects are used through their getters.

Parsing, decoding and judgement live in portable code under `src/core/os/` and
`src/core/rules/os_security.cpp`, with unit tests on synthetic CBS.log text and readings.

## Sources

| Area | Read from | Needs admin |
|---|---|---|
| Pending restart | Keys `...\Component Based Servicing\RebootPending`, `...\WindowsUpdate\Auto Update\RebootRequired`; value `Session Manager\PendingFileRenameOperations(2)`; `ActiveComputerName` vs `ComputerName` | No |
| Component store | Last DISM `Summary:` block (detected / repaired corruption) in the tail (16 MB) of `%windir%\Logs\CBS\CBS.log` | Usually no |
| System File Checker | Last sfc run's `[SR]` lines in the same log: start, finished, files repaired, files it could not repair | Usually no |
| Windows Update | `wuauserv` start type; Windows Update Agent `IUpdateSearcher::QueryHistory` (local, `Online` off); `Win32_QuickFixEngineering` install dates as fallback | No |
| Antivirus | `ROOT\SecurityCenter2` `AntiVirusProduct` (name, `productState`) | No (absent on Windows Server) |
| Defender | `ROOT\Microsoft\Windows\Defender` `MSFT_MpComputerStatus`: running mode, real-time protection, tamper protection, signature age and version, last quick and full scan | No |
| Firewall | `INetFwPolicy2::get_FirewallEnabled` for the domain, private and public profiles | No |
| UAC | `HKLM\...\Policies\System` `EnableLUA`, `ConsentPromptBehaviorAdmin`, `PromptOnSecureDesktop` | No |
| Core isolation | `ROOT\Microsoft\Windows\DeviceGuard` `Win32_DeviceGuard` (VBS status, running and configured services; 2 = memory integrity) | No |
| SMBv1 | `Win32_OptionalFeature` `SMB1Protocol` install state | No |
| BitLocker | `Win32_EncryptableVolume.ProtectionStatus` when elevated; otherwise Explorer's `System.Volume.BitLockerProtection` property per fixed drive | WMI yes; shell no |
| Activation | `SoftwareLicensingProduct` for Windows' application id with a product key: `LicenseStatus` | No |
| Restore points | `ROOT\DEFAULT` `SystemRestore`: count and newest | Usually yes |
| Temp folders | Size of `%TEMP%` and `%windir%\Temp`, capped at 200 000 files or 1.5 s each | `%windir%\Temp` usually yes |

Secure Boot and TPM stay in the system overview (`security.secure_boot` is read there).

DISM `/CheckHealth` is not offered. It needs administrator rights and starts an external
servicing session, and the CBS.log summary already gives the last result. If no DISM summary
is in the current log, the component store is reported as "could not verify" with that
reason.

## Rules

See `docs/RULES.md`.

- `os.pending-reboot`: any marker set is possible.
- `os.component-store`: corruption left after the last DISM scan is confirmed.
- `os.sfc-result`: files the last sfc run could not repair are possible (dated, since they may have been fixed since). Repaired files are info.
- `os.update-service`: disabled is possible.
- `os.update-age`: no successful install for 60 days or more is possible (heuristic). Microsoft Defender updates (definitions, KB2267602, nearly every day, and the antimalware platform, KB4052623) are left out of the update history, so they cannot make a PC with months-old Windows updates look current.
- `os.activation`: info only.
- `security.antivirus`: no enabled product, or enabled but out of date, is possible. The `productState` bit layout is not documented by Microsoft, which the rule's source text says.
- `security.defender`: off is possible. Off while another antivirus is active is info, because Windows does that by design. If Defender cannot be read while a third-party product is active, it is shown without a finding.
- `security.defender-signatures`: 7 days or older while Defender is active is possible.
- `security.firewall`: any profile off is possible.
- `security.uac`: off or "never notify" is possible.
- `security.smb1`: enabled is possible.
- `security.memory-integrity`: off is info.
- `security.bitlocker`: info only.

## Probe

`pchc_platform_probe --os` prints the raw registry, CBS.log, update history, firewall,
BitLocker and temp folder reads. `--smoke` checks that the registry reads and the temp
measurement work, and prints the rest as INFO.
