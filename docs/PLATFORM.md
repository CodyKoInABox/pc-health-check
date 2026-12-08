# Platform helpers

The layer collectors build on. It turns Windows interfaces into the model's honest values:
a measurement, or **unavailable plus a reason**. Nothing in it throws across a module
boundary, and nothing in it changes the PC.

## Conventions

- **`Result<T>`** (`core/result.h`) is the only error channel. `ok()` gives `value()`;
  otherwise `error()` is a plain-language reason that goes straight into
  `Unavailable{reason}` or a finding's evidence. There is no throwing accessor.
- **Pure parsing, thin I/O.** Every format is decoded by portable code in `src/core`
  (unit-tested on Linux, under ASan/UBSan, with synthetic blobs). The Windows wrappers in
  `src/platform` only fetch bytes. A new data source follows the same split.
- **Unknown stays unknown.** A raw value that is the spec's "unknown" marker becomes
  `nullopt` or `Unavailable`, never `0`, `""` or a default.
- **Read-only.** The registry wrapper opens `KEY_READ` only and has no write API. The WMI
  wrapper only runs `SELECT` queries. Firmware tables are read through the OS.
- **System32 only** for run-time loaded DLLs.

## Pieces

| Header | Purpose | Notes |
|---|---|---|
| `core/text.h` | UTF-8/UTF-16LE conversion, hex, trim, join, overflow-checked parsing | Malformed UTF-8 becomes U+FFFD |
| `core/smbios.h` | SMBIOS parser + typed views (BIOS, system, board, chassis, CPU, memory array/device) | Bounds-checked; `truncated` + `parseNote`; fields present only if the structure is long enough |
| `core/registry_data.h` | REG_* payload decoding | QWORD above INT64_MAX stays exact text; size mismatches fail |
| `core/cim.h` | CIM datetime to UTC ms, WBEM error text | Intervals and wildcards are rejected, not guessed |
| `platform/handle.h` | `UniqueHandle`, `UniqueRegKey` | Move-only RAII |
| `platform/com.h` | `ComApartment` (MTA), `ComPtr`, `Bstr`, `Variant` | One `ComApartment` per thread that uses COM |
| `platform/win_error.h` | `win32ErrorMessage`, `hresultMessage` | Message plus numeric code |
| `platform/dll.h` | `DynamicLibrary::loadSystem`, `loadFromProgramFiles` | Bare file names, System32 search only; Program Files path from HKLM, no `..`, imports from its folder and System32 |
| `platform/registry.h` | `RegKey` read-only registry | 64-bit view by default; enumerates keys and values |
| `platform/firmware.h` | `readFirmwareTable`, `enumFirmwareTables`, `readSmbios`, `firmwareType` | No driver, no admin rights |
| `platform/wmi.h` | `WmiConnection::connect/query` over raw COM | Per-row timeout and row cap; NULL becomes `Unavailable` |
| `core/storage/*.h` | NVMe SMART / Health log and Identify Controller parsers, ATA IDENTIFY / SMART data / threshold parsers and SAT sense decoding, attribute interpretation, `STORAGE_DEVICE_DESCRIPTOR` and protocol-data parsers, serial masking, disk and volume facts | Bounds-checked; truncated, all-zero or bad-checksum sectors fail with a reason; 128-bit counters stay exact; vendor-specific raw values are shown, not interpreted |
| `platform/storage.h` | `listPhysicalDisks`, `readDisk`, `readVolumes` | Opens `\\.\PhysicalDriveN` without read/write access where it can; NVMe queries fall back to a read-only handle. ATA SMART (SATA: `IOCTL_ATA_PASS_THROUGH`, then `SMART_RCV_DRIVE_DATA`; USB: SAT (16), then (12)) needs a read/write handle, through which only the four read-only commands in `core/storage/ata.h` are sent |
| `core/events/*.h` | Event XML reader, event record decoding, classification, incident merging, dump header parser (see `docs/STABILITY.md`) | No DTDs or external entities; malformed XML fails with a reason |
| `platform/eventlog.h` | `readEvents` over `EvtQuery`/`EvtNext`/`EvtRender`, messages via `EvtFormatMessage` | Newest first, record cap, per-batch timeout; read-only API surface; every `GetLastError()` is preceded by clearing it, because Wine's `EvtQuery` is a stub that returns NULL without an error code (the smoke run once showed a stale "Insufficient buffer" from an unrelated call) |
| `core/gpu/*.h` | NVML entry point declarations and reader, PCI hardware-ID parsing, GPU component builder, labels (see `docs/GPU.md`) | Reads through a function table, so tests use a fake NVML |
| `platform/dxgi_adapters.h` | `listDxgiAdapters` (DXGI, DXGI 1.4 memory use, D3D12 UMA) | `dxgi.dll` / `d3d12.dll` loaded from System32 at run time |
| `platform/active_tests.h` | `runCpuLoad`, `runMemoryTest`, `runDiskReadTest` (opt-in active tests, see `docs/ACTIVE-TESTS.md`) | Only from the Active Tests window; hard time limits; cancel within about a second; the disk test writes one delete-on-close temp file in %TEMP% and nothing else, the raw-volume read is `GENERIC_READ` |
| `platform/display_devices.h` | `listDisplayDevices` (SetupAPI device properties) | Missing property = not reported; failed query = reason |
| `platform/nvml.h` | `readNvidiaGpus` | `nvml.dll` from System32, else NVSMI under Program Files |
| `core/os/*.h` | CBS.log sfc/DISM parser, Security Center / UAC / licensing / BitLocker / Device Guard decoders, servicing and security component builder, labels (see `docs/OS_SECURITY.md`) | Pure; tested on synthetic log text |
| `platform/os_state.h` | `readPendingRestart`, `readServiceStartType`, `readUacValues`, `readCbsLogTail`, `measureFolder` | `KEY_READ` only; CBS.log read-only with full sharing; folder walk capped |
| `platform/security_com.h` | `readUpdateHistory` (WUA, offline), `readFirewallProfiles` (INetFwPolicy2 getters), `readBitLockerFromShell` | Getters only; the shell query runs on its own STA thread |
| `platform/crash_dumps.h` | `dumpLocations`, `scanDumpFolder`, `scanDumpFile` | Read-only with full sharing; header bytes only; access denied becomes an error with the reason |
| `core/devices/*.h` | Device Manager problem codes in plain language, device snapshots to components, link state from adapter rows, Devices tab rows (see `docs/DEVICES.md`) | Pure; privacy masking and hashed ids; missing data is `Unavailable` with a reason |
| `platform/devices.h` | `enumeratePresentDevices`, `readDriverSignatures`, `readNetworkLinks`, `readSpeedSetting` | SetupAPI/CfgMgr32 read only; signatures and link state through WMI; the driver key is opened with `KEY_READ` |
| `platform/device_props.h` | `devprop::string`, `stringList`, `uint32`, `fileTimeUnixMs` (SetupDiGetDevicePropertyW) | Shared by the display and NVMe listings; missing property = nullopt, failed query = reason |
| `core/config/*.h` | Startup entry decoding and counts, display mode helpers, configuration component builder, labels (see `docs/CONFIG.md`) | Pure; tested on synthetic readings |
| `platform/config_state.h` | `readStartupRegistryAndFolders`, `readLogonTasks`, `readDisplays`, `readGraphicsSettings`, `listNvmeLinks` | `KEY_READ` only; Task Scheduler and display APIs are getters; nothing is enabled, disabled or changed |
| `core/power/*.h` | Battery IOCTL reply parsers, battery and power-settings components, Power tab labels (see `docs/POWER.md`) | Pure; bounds-checked; relative capacity and "not reported" values stay unavailable with a reason |
| `platform/power.h` | `readBatteries`, `readPowerSettings` | Only the three read-only battery queries can be sent; power plan values and sleep capabilities are read-only |

## Example

```cpp
ComApartment com;                          // once per thread using COM
auto wmi = WmiConnection::connect();
if (!wmi) return unavailable(wmi.error());
auto rows = wmi->query(L"SELECT Model, Size FROM Win32_DiskDrive");
if (!rows) return unavailable(rows.error());
for (const WmiRow& row : rows->rows) {
    const Value* model = row.find(L"Model");   // Value, possibly Unavailable{"provider returned no value"}
    ...
}

auto smbios = readSmbios();                // SMBIOS memory modules, fully typed
if (smbios) for (const auto& dimm : memoryDevices(*smbios)) { /* dimm.speedMTs, dimm.populated ... */ }
```

## Testing

- Portable parsers: `ctest --preset host-tests` (also run with `-fsanitize=address,undefined`
  during development).
- Windows wrappers: `pchc_platform_probe --smoke` (built with `-DPCHC_BUILD_TOOLS=ON`; the
  `msvc` preset registers it with `ctest`, so CI runs it on a real Windows runner). It also
  runs under Wine. `pchc_platform_probe` with no arguments prints what the helpers read on
  the current machine, and `--wmi "<WQL>"` / `--reg <key> [value]` run ad-hoc reads. `--storage` prints every disk and
  volume fact the storage collector reports (run it elevated to include NVMe health and ATA SMART).
