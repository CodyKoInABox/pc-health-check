# Processor collector

`cpu` reads what the processor and Windows report about the CPU, without a driver, without
administrator rights (the ACPI zones are the one part that usually needs them) and without
network access. It never changes a setting. Sampling the performance counters takes about
2.5 s (5 samples, 500 ms apart) and is cancellable.

## Layout

| Layer | Files | Role |
|---|---|---|
| Pure core (Linux-tested) | `src/core/cpu/` | `cpuid` decodes raw CPUID registers; `topology` parses `GetLogicalProcessorInformationEx` buffers; `signals` summarizes counter samples, decodes the microcode revision and checks ACPI readings; `cpu_report` builds components and findings |
| Windows I/O | `src/platform/cpu.*` | Executes CPUID, reads the topology buffer, samples PDH counters, `CallNtPowerInformation`, `IsProcessorFeaturePresent`, WMI `ROOT\WMI`, the active power scheme |
| Collector | `src/collectors/cpu_collector.*` | Calls the two above; `Partial` when CPUID, topology, counters or ACPI zones were unavailable |

`pchc_platform_probe --cpu` prints exactly what the app shows; `--smoke` includes CPU checks.
The topology parser's byte offsets are pinned to the SDK structures by `static_assert` in
`platform/cpu.cpp`, and the system overview's core counts now come from the same parser.

## Components and facts

The UI lists `cpu/...` components on the **Processor** tab; the power plan is a Configuration
component and appears under **OS & Security**. Keys marked **rules** are read by the rules engine.

| Component (category) | Keys | Source |
|---|---|---|
| Processor (Processor) | `cpu.name`, `cpu.vendor`, `cpu.signature` | CPUID 0, 1, 80000002h-4h |
| | `cpu.microcode` | Registry `CentralProcessor\0\Update Revision` (MSR 8Bh image; Intel: high 32 bits, AMD: low 32 bits) |
| | `cpu.packages`, `cpu.cores`, `cpu.threads`, `cpu.performance_cores` / `cpu.efficient_cores` (hybrid only), `cpu.smt`, `cpu.numa_nodes` | `GetLogicalProcessorInformationEx` |
| | `cpu.cache_l1d`, `cpu.cache_l1i`, `cpu.cache_l2`, `cpu.cache_l3` ("count × size (ways, line)") | same |
| | `cpu.instruction_sets` | CPUID 1, 7, 80000001h |
| | `cpu.virtualization_supported`, `cpu.virtualization_enabled`, `cpu.hypervisor_present`, `cpu.hypervisor` | CPUID 1 / 80000001h / 40000000h, `IsProcessorFeaturePresent(PF_VIRT_FIRMWARE_ENABLED)` |
| | `cpu.base_mhz` | CPUID 16h (Intel), else `CallNtPowerInformation` MaxMhz |
| | `cpu.max_boost_mhz` | CPUID 16h only (unavailable elsewhere; never estimated) |
| | `cpu.effective_mhz`, `cpu.utilization_pct` | PDH `Processor Frequency` × `% Processor Performance`, `% Processor Time` (averages) |
| | `cpu.performance_limit_pct` (**rules**, evidence), `cpu.thermal_throttling_observed` (**rules**) | PDH `% Performance Limit` |
| | `cpu.temperature_c` | Always Unavailable: needs a kernel driver |
| Motherboard ACPI thermal zone (not the CPU die) (Thermal) | `acpi.zone_temperature_c` | WMI `MSAcpi_ThermalZoneTemperature` (tenths of Kelvin) |
| Power plan (Configuration) | `power.plan_name`, `power.plan_guid` (**rules**), `power.on_ac` (**rules**) | `PowerGetActiveScheme`, `PowerReadFriendlyName`, `GetSystemPowerStatus` |

## Judgement and honesty

- **Throttling** (`cpu.thermal-throttling`, see `docs/RULES.md`): Microsoft defines
  `% Performance Limit` as the performance the processor may deliver, reduced by power policy,
  a power budget or overheating; 100 means not limited. The collector reports throttling as
  observed when the limit is below 100 in at least half of the samples. It is a heuristic over a
  few mostly idle seconds: "not observed" does not prove the CPU never throttles under load.
- **Die temperature** stays *Unavailable (requires a kernel driver)*. Reading it needs ring-0 MSR
  access, and this program ships no driver (see `docs/ARCHITECTURE.md`).
- **ACPI thermal zones** are firmware values from the motherboard, often fixed or stale. They are
  labelled as such, shown for reference only, never used as the CPU temperature, and values
  outside 10-105 °C are rejected as implausible.
- **Virtualization** under a hypervisor: CPUID shows what the hypervisor exposes, so a missing
  VT-x/AMD-V bit is reported as *hidden by the running hypervisor*, not as unsupported.
  "Microsoft Hv" is normal on physical PCs with Hyper-V, Memory integrity (VBS), WSL2 or Sandbox.
- **Clocks**: `cpu.max_boost_mhz` is only shown when the CPU reports it (CPUID 16h, Intel); AMD
  CPUs do not, and nothing is estimated. `CallNtPowerInformation` CurrentMhz is not used: on
  current Windows it often just repeats the base clock.

Not in this collector: processor-power events from the event log (Kernel-Processor-Power) and
corrected machine-check errors (WHEA) belong to the stability collector.
