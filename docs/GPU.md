# Graphics adapters

The GPU collector (`src/collectors/gpu_collector.cpp`, id `gpu.adapters`) builds one
`gpu/N` component per hardware graphics adapter. It is read-only and passive: no GPU load,
no driver settings touched. Software adapters (Microsoft Basic Render Driver / WARP) are
skipped. All matching, normalisation and judgement is portable code under `src/core/gpu/`
and `src/core/rules/gpu.cpp`, unit-tested with a fake NVML function table
(`tests/fake_nvml.h`).

## Sources

| Source | Read with | Gives |
|---|---|---|
| DXGI | `CreateDXGIFactory1`, `EnumAdapters1`, `GetDesc1` (`dxgi.dll` from System32) | Name, PCI vendor/device/subsystem/revision, dedicated and shared memory, LUID. DXGI can list one GPU twice under two LUIDs; an entry with the same name, ids and memory as an earlier one, for which the device properties have no device left, is shown once with `gpu.dxgi_other_luid` (kept separate when the device properties could not be read) |
| DXGI 1.4 | `IDXGIAdapter3::QueryVideoMemoryInfo` (local segment) | The OS video memory budget for a program. A zero budget is treated as "not reported". `CurrentUsage` is not shown: it is the calling program's own use (0 MB for this tool), not the GPU's; NVML's figure is shown on NVIDIA cards. |
| Direct3D 12 | `D3D12CreateDevice` + `D3D12_FEATURE_ARCHITECTURE` (`d3d12.dll`, optional) | Integrated (UMA) or discrete. Without D3D12 the type is unavailable with the reason. |
| SetupAPI | Display class devices, `SetupDiGetDevicePropertyW` | Hardware ID, PCI bus, driver version / date / provider, PCIe link width and speed now and maximum (`DEVPKEY_PciDevice_*`) |
| NVML | `nvml.dll` from System32, else `<Program Files>\NVIDIA Corporation\NVSMI\nvml.dll` | NVIDIA only: temperature and the card's slowdown / shutdown / max-operating limits, fan %, graphics and memory clocks (now and max), power draw and enforced limit, clocks event reasons, PCIe link, utilisation, P-state, memory, ECC mode and counters |

Matching: SetupAPI devices and NVML devices are matched to DXGI adapters by PCI vendor and
device id (subsystem too when both report it); among identical cards NVML is matched by
PCI bus number. If DXGI fails, components are built from the SetupAPI devices alone.

PCIe link facts come from the device properties first (every vendor) and from NVML only
when Windows did not report them.

### NVML

The entry points are declared in `src/core/gpu/nvml_api.h` from the public NVML API
reference (https://docs.nvidia.com/deploy/nvml-api/); no NVIDIA header or import library
is used. The versioned exports (`nvmlInit_v2`, `nvmlDeviceGetCount_v2`,
`nvmlDeviceGetHandleByIndex_v2`, `nvmlDeviceGetPciInfo_v3`) are the ones `nvml.h` maps the
plain names to. A missing export (older driver) leaves only that value unavailable with
"This driver's NVML has no ...". `nvmlDeviceGetCurrentClocksEventReasons` falls back to the
older `nvmlDeviceGetCurrentClocksThrottleReasons`. ECC counters are read only when ECC is
enabled (GeForce cards report "not supported"). NVML is initialised and shut down inside
one read; the library is unloaded afterwards. The Program Files folder comes from
`HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\ProgramFilesDir`, never from the
environment, and the DLL's own imports resolve from its folder and System32 only.

### AMD and Intel

AMD sensor reading (ADLX/ADL) is not implemented: AMD adapters report temperature as
unavailable, saying whether `atiadlxx.dll` is installed. Intel graphics expose no public
sensor library; they get DXGI and SetupAPI data only, with the reason for the missing
sensors. Other vendors are treated the same way.

## Rules

| Rule | Confirmed | Possible | Notes |
|---|---|---|---|
| `gpu.temperature` | At or above the card's slowdown or shutdown limit | At or above its max operating limit | Judged only against limits the driver reports; without them the reading is Info. |
| `gpu.throttling` | never | Thermal (software or hardware), hardware slowdown or power brake in the clocks event reasons | Power cap alone is Info (normal under load). One reading at scan time. |
| `gpu.ecc-errors` | Uncorrected ECC errors (lifetime or since driver load) | never | Corrected errors are Info. No finding when ECC is off. |
| `gpu.driver-age` | never | Driver package dated 730 days or more ago | Heuristic. |
| `gpu.pcie-link-width` | never | Link narrower than the card's maximum | Existing hardware rule; now fed by SetupAPI or NVML. Link *speed* drops at idle by design and is not judged. |

Display driver resets (TDRs) stay in the Stability history (`stability.gpu-resets`); the GPU
rules do not repeat them.

## What to verify on a real machine

- NVML loads (System32 on current drivers) and the GPU count matches.
- Temperature, slowdown / shutdown limits, fan, power and limit match `nvidia-smi -q`.
- Clocks event reasons at idle (usually idle) and under a game (power cap / none).
- PCIe width and speed at idle and under load (speed drops at idle; width should not).
- Driver date and version match Device Manager; VRAM use matches Task Manager.
- Integrated vs discrete on laptops with two GPUs.

Probe: `pchc_platform_probe --gpu` prints the raw DXGI / SetupAPI / NVML reads and the
built components.
