# Stability history

The stability collector (`src/collectors/stability_collector.cpp`, id `stability.events`)
reads what Windows already recorded about crashes and hardware errors. It is read-only:
event logs are queried with `EvtQuery`/`EvtNext`/`EvtRender`, crash dumps are opened for
reading with full sharing and only their header is read, and the Reliability Monitor index
comes from a WMI `SELECT`.

All parsing and judgement is portable code under `src/core/events/`, unit-tested on
synthetic event XML in the exact shape `EvtRender(EvtRenderEventXml)` returns
(`tests/event_fixtures.h`). The platform layer only moves bytes.

## Windows

| Window | Used for |
|---|---|
| 30 days | The counts the rules judge (`events.*` facts, `events.window_days` = 30). |
| 90 days | What is read, listed on the Stability tab, and attached as evidence: `<key>.count_90d`, `<key>.first_seen`, `<key>.last_seen`, `<key>.recent.N` (newest 5). |

Each query reads newest first and stops at 5000 records; if a query hits that cap, an
`events.scan_note.<log>` property says the counts are a lower bound.

## Event sources

Only these records are recognised (`classify.cpp`); everything else is ignored, not guessed.

| Signal | Log | Provider | Event IDs | Notes |
|---|---|---|---|---|
| Hardware error (fatal) | System | Microsoft-Windows-WHEA-Logger | any | Level Critical or Error. Error source named from `ErrorSource` (MCE, CMC, PCIe, ...). |
| Hardware error (corrected) | System | Microsoft-Windows-WHEA-Logger | any | Level Warning. Informational WHEA records are skipped. |
| Bug check | System | Microsoft-Windows-WER-SystemErrorReporting (or legacy BugCheck) | 1001 | Stop code from `param1`, named for common codes. |
| Bug check / unexpected shutdown | System | Microsoft-Windows-Kernel-Power | 41 | A bug check when `BugcheckCode` is non-zero, else an unexpected shutdown. Its detail says when `LongPowerButtonPressDetected` (held power button), `PowerButtonTimestamp` (button pressed just before) or `SleepInProgress` (sleep transition) was set. |
| Unexpected shutdown | System | EventLog | 6008 | |
| Disk error | System | disk, storahci, stornvme, storport, iaStorA/AC/AVC/V, nvstor, amdsata | 7, 11, 51, 129, 153 | Warning or worse. Bad block, controller error, paging error, device reset, retried I/O. |
| File system | System | Microsoft-Windows-Ntfs / Ntfs | 55, 98 | 98 only at Warning or worse (at Information it reports a healthy volume). |
| GPU reset | System | Display | 4101 | Display driver stopped responding and recovered (TDR). |
| App crash | Application | Application Error | 1000 | Application and faulting module. |
| App hang | Application | Application Hang | 1002 | |

## One restart, one incident

A blue screen leaves BugCheck 1001 and Kernel-Power 41 on the next boot, and usually
EventLog 6008 too. Records within 15 minutes of each other are merged (`aggregate.cpp`):

- each Kernel-Power 41 joins the nearest BugCheck 1001 that has no 41 yet (the 1001 keeps
  its stop code, or takes the 41's);
- each EventLog 6008 joins the nearest bug check or Kernel-Power 41 incident that has no
  6008 yet;
- two 1001s or two 41s never merge: each one is a separate boot.

So `events.bugchecks` counts blue screens, and `events.unexpected_shutdowns` counts other
unclean restarts (power loss, hard reset, hang), never the same restart twice.

## Crash dumps

`CrashControl\MinidumpDir` and `CrashControl\DumpFile` give the locations (defaults
`%SystemRoot%\Minidump` and `%SystemRoot%\MEMORY.DMP`). For each `*.dmp` the date, size
and the bug check code from the `DUMP_HEADER32/64` header are listed. The dump is not
analysed. The Minidump folder is readable by administrators only: as a standard user it is
reported as "not checked" with the reason.

## Reliability Monitor

`Win32_ReliabilityStabilityMetrics` gives Windows' own 1-10 stability index; the latest
value is shown as information (`stability.reliability-index`), never turned into a verdict.
If the class has no rows (its data collection task is disabled), the index is unavailable
with that reason. `Win32_ReliabilityRecords` is not read: it is built from the same event
log records counted above and would count them twice.

## Unavailable data

A log that cannot be read makes every count from that log `Unavailable` with the reason, so
the rules report "could not verify" instead of "no problems". The run is marked Partial and
the Scan log page says what was missing.
