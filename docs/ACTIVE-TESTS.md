# Opt-in active tests

`Tools > Active Tests (optional)...` opens a separate window with tests that put the computer
under load. They are **never part of the check-up**: Start Diagnosis never runs them, and
nothing runs until the user presses a test's Run button and confirms.

Every test:

- shows a confirmation first: what it does, how long it takes, the heat, fan noise and battery
  use to expect, and that it can be cancelled at any time;
- has a hard time limit enforced by the runner itself (the UI cannot ask for more);
- runs on worker threads at below-normal priority, so the window stays responsive;
- stops within about a second of Cancel (the probe measures this: `pchc_platform_probe --active`);
- changes nothing on the PC (the disk test's temporary file is the only write, see below).

Results go into the report as components with ids under `active/` and names starting with
"Active test:", plus a run entry under `active.`; the rules in `src/core/rules/active.cpp`
turn them into findings (see `docs/RULES.md`). JSON marks them with `"activeTest": true`
(`docs/REPORT-FORMAT.md`). They stay in the report for the rest of the session, also across a
new check-up, and a test run again replaces its previous result.

The code is split as everywhere else: pure logic in `src/core/active/` (known answers, pattern
generators and verifiers, statistics, disk classes, components), unit-tested on Linux; Windows
calls in `src/platform/active_*.cpp`; the window in `src/ui/active_tests_window.cpp`.

## CPU sustained load

| | |
|---|---|
| Duration | 30 s, 60 s (default), 2 or 5 min. Hard limit 5 min (`active::kCpuMaxSeconds`). |
| Load | One worker thread per logical processor (all processor groups), below-normal priority. |
| Workload | `core/active/workload.cpp`: a 64-bit integer chain (xorshift, multiply) and a dependent chain of IEEE 754 double additions, multiplications, divisions and square roots, about 5 ms per unit. These operations are exactly specified, the build uses no fast-math or FMA contraction, so every x86-64 CPU and compiler gives the same bits. |
| Check | Every unit is compared with the answer compiled into the program (32 seeds; the unit test recomputes all of them on GCC, Clang and MSVC). **Any difference is a computation error: confirmed.** |
| Observed | Once a second: `% Processor Performance` x `Processor Frequency` (effective clock), `% Performance Limit`, `% Processor Time` (Processor Information(_Total), English counter names). Every 5 s: ACPI thermal zones (WMI `MSAcpi_ThermalZoneTemperature`). |
| Reported | Clock before the load, at its start (highest in the first quarter), sustained (average of the second half), the drop between them, lowest performance limit, share of samples limited, hottest zone. |
| Temperature guard | Stops when a zone reaches its lowest ACPI critical trip point (`_CRT`, where the OS must shut down) minus 5 °C, or 90 °C when no plausible trip point is reported. |
| Not available | The CPU's own (die) temperature: it needs a kernel driver (MSR access), which this tool never installs. ACPI zones are motherboard sensors and many machines expose none; the window says so before the test starts. |

Findings: `active.cpu.computation` (errors = confirmed), `active.cpu.clock` (limited in at
least half the samples **and** a clock drop of at least 10 % = possible, heuristic),
`active.cpu.temperature` (stopped by the guard = possible; otherwise the hottest zone as info).

## Memory pattern test (user space)

| | |
|---|---|
| Size | min(50 % of *available* physical memory, 4 GB), always leaving at least 1 GB available; at least 64 MB or the test does not run (`active::memoryTestBytes`). |
| Patterns | Walking ones, walking zeros, address in address, address complement, two random passes (`core/active/memory_patterns.h`). Each pass writes the whole buffer on up to 8 threads, then verifies every word. |
| Duration | Usually under a minute; hard limit 10 min. |
| Result | Any mismatch is **confirmed**: a value written to memory came back different. The first mismatches are recorded with address, written and read values. |

**What it cannot do.** The test only reaches memory Windows gives this program. Memory used by
Windows, drivers and other programs is never tested, the program cannot choose physical
addresses, and Windows may page parts of the buffer to disk. It is a quick check and **not a
replacement for Windows Memory Diagnostic (`mdsched.exe`) or MemTest86**, which run before
Windows starts and test nearly all memory. The window, the confirmation and the finding all
say this.

## Disk read speed (read-only apart from one temporary file)

| | |
|---|---|
| File | One file in `%TEMP%` (`PC-Health-Check-read-test-<pid>.tmp`), 256 MB, 1 GB (default) or 4 GB. Created with `FILE_FLAG_DELETE_ON_CLOSE`, so Windows removes it when the test ends, also if the program is closed or crashes; the report records that it is gone. Filled with pseudo-random data so compressing or deduplicating drives cannot shortcut the reads. |
| Free space | Runs only with the file size plus max(2 GB, 10 % of the volume) free. |
| Sequential read | The whole file in 1 MiB blocks, 4 requests in flight, `FILE_FLAG_NO_BUFFERING` (no Windows cache). |
| Random read | 4 KiB at random aligned offsets in the file, 1 in flight, for 10 s: reads per second, median and 99th percentile latency. |
| Raw volume (optional) | Checkbox. Reads the start of the temp folder's volume (`\\.\C:`) sequentially, the same size as the file. The volume is opened `GENERIC_READ` with no buffering: it **cannot** be written through that handle. Needs administrator rights. |
| Hard limit | 5 min for the whole test. |

**Writes.** The temporary file is the only thing the test writes, on any volume. Nothing is
written to the raw volume, to other files, or to the registry.

**Class comparison.** The disk holding the temp folder is found with
`IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS` and read with the storage collector's own query
(bus type, media type). Bus NVMe = NVMe SSD; SATA/ATA/SAS/SCSI with SSD or HDD media = SATA
SSD or HDD; anything else (USB, SD, RAID, Storage Spaces, virtual disks) has no class and is
shown without a comparison. Ballparks (`src/core/rules/thresholds.h`):

| Class | Typical sequential read | Basis | "Far below" (possible) |
|---|---|---|---|
| HDD | 100-250 MB/s | Data sheets of 5400-7200 rpm drives [vendor] | < 35 MB/s |
| SATA SSD | 500-560 MB/s | SATA 6 Gb/s carries at most ~600 MB/s after 8b/10b [spec]; data sheets [vendor] | < 150 MB/s |
| NVMe SSD | 1,500-7,400 MB/s | PCIe 3.0 x4 ~3.9 GB/s, 4.0 x4 ~7.9 GB/s [spec]; data sheets [vendor] | < 500 MB/s |

The floors are about a third of the low end of each range [heuristic] and only ever give
"possible": a busy disk, an antivirus scan or power saving can explain a slow result. Files
under 256 MB are not judged. The PCIe link of an NVMe drive is reported by the Configuration
check but not yet tied to the disk here, so there is one NVMe class.

## GPU

Not included (TODO). A D3D stress test would need a render loop, its own temperature guard
from NVML / ADLX and careful handling of driver resets; the GPU tab already shows sensors,
throttle reasons and the driver.

## Verified so far

- Unit tests: known answers on all compilers, pattern round trips and bit-flip detection, size
  cap, statistics, classes, components, rules, JSON marking.
- Wine (headless): all three runners complete, the temporary file is deleted, and each
  returns within 200 ms of a cancel (`pchc_platform_probe --active`). Wine has no performance
  counters, ACPI zones or disk extents, so clock, temperature and class are unavailable there.
- Not yet on real hardware: clock and throttle sampling under load, the temperature guard,
  multi-group (> 64 logical processor) placement, unbuffered I/O speeds and the raw-volume read.
