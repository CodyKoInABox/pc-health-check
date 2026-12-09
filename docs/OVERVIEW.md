# Overview page

The **Overview** page sits right below the Health summary (`docs/HEALTH.md`): one CPU-Z-style line per main part,
with a status for each, followed by the uptime and lifetime figures. It is built by
`src/core/dashboard/dashboard.*` from the finished report only. It reads facts other collectors
recorded and findings the rules produced, so it probes nothing and adds no data. The HTML and
text exports render the same model.

## Specifications and health

| Row | Value (facts) | Status from these findings | Opens |
|---|---|---|---|
| Processor | `cpu.name`, cores / threads, `cpu.base_mhz` (or `cpu.nominal_mhz`), `cpu.max_boost_mhz` | category Processor or Thermal | Processor |
| Motherboard | `board.manufacturer` / `board.model`, `bios.version`, `bios.date`, `firmware.mode` | `config.bios-age`, `system.firmware`, `system.machine` | System |
| Memory | `memory.installed_gib`, `memory.type`, modules / slots, `memory.configured_mhz` (and `memory.rated_mhz` when higher) | category Memory | Memory |
| Graphics (one per adapter) | name, `gpu.dedicated_memory_mb`, NVIDIA or Windows driver version, `gpu.temperature_c` | category Graphics about this adapter, `stability.gpu-resets` | GPU |
| Disk N (one per drive) | `disk.model`, `disk.capacity_gb`, `disk.bus_type`, wear (`nvme.percentage_used` or `ata.ssd_life_remaining_pct`), `disk.temperature_c` | category Storage about this drive, its `config.nvme-link`, and its volumes (from `volume.disks`) | Storage |
| Windows | `os.name`, `os.version`, `os.build`, `os.install_date` | categories OS integrity and Security | Windows & Security |
| Network | connected adapters (`adapter.media` = Connected) and their kind | `network.*` about a connected adapter, `network.overall` | Network |
| Stability | the most serious stability finding's title | category Stability | Stability |
| Settings and drivers | the most serious configuration finding's title | category Configuration | Configuration |

Status words, from the worst finding: **Problem** (confirmed) > **Possible problem** > **Good**
(with "n not verified" when some checks could not read their data) > **Not verified** (only
unavailable results) > **Not checked** (no result at all). A drive whose own health data could
not be read (for example a USB SSD without administrator rights) is **Not verified** even when
its volumes look fine, because free space says nothing about the drive's health. No score is
computed.

## Uptime and lifetime

| Row | Value | Kind |
|---|---|---|
| Uptime | `os.uptime` since `os.last_boot`, plus the last power-on when Fast Startup made it later | Counter |
| Fast Startup | `lifetime.fast_startup` (or `power.fast_startup`) and what it means for uptime | Setting |
| Windows installed | `os.install_date` and its age | Recorded date |
| Power-on history | `lifetime.awake_h` since `lifetime.log_since`, starts and resumes | Event log (minimum) |
| Disk N (model) | power-on hours, power cycles, unsafe shutdowns, data written | Drive counter |
| Graphics card | `lifetime.gpu_on_hours_estimate` since `lifetime.estimate_from`, install date | Estimate |
| Monitor | EDID manufacture date, first connected | EDID / Recorded date |

See [LIFETIME.md](LIFETIME.md) for the sources and limits of each figure.

Select a row to see the findings behind its status and the source of its value. Double-click the row, or press Enter, to open its page.
