#!/usr/bin/env python3
"""Write site/demo-report.json: a made-up PC Health Check report for the online Report Viewer.

Every value here is invented (computer "DEMO-PC", fake serials, no user names or addresses).
The shape follows docs/REPORT-FORMAT.md (schema version 1) and the keys real reports use, so the
viewer shows the demo the same way it shows a real report.

Usage: python3 tools/make_demo_report.py
"""
import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
OUT = ROOT / "site" / "demo-report.json"

STARTED_MS = 1796990400000  # 2026-12-11 12:00:00 UTC
FINISHED_MS = STARTED_MS + 14_250


def utc(ms):
    import datetime
    return datetime.datetime.fromtimestamp(ms / 1000, datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%S.") + f"{ms % 1000:03d}Z"


def p(key, value, unit="", source=""):
    if isinstance(value, bool):
        t = "bool"
    elif isinstance(value, int):
        t = "int"
    elif isinstance(value, float):
        t = "float"
    else:
        t = "string"
    return {"key": key, "type": t, "value": value, "unit": unit, "source": source}


def na(key, reason, unit="", source=""):
    return {"key": key, "type": "unavailable", "reason": reason, "unit": unit, "source": source}


def comp(cid, category, name, props):
    return {"id": cid, "category": category, "name": name, "properties": props}


NVME = "NVMe SMART/Health log (LID 02h)"
ATA = "ATA SMART READ DATA"
REG_OS = "Registry: HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion"
EVT = "System event log"

components = [
    comp("system/os", "system", "Operating system", [
        p("os.name", "Windows 11 Pro", source=REG_OS), p("os.edition", "Professional", source=REG_OS),
        p("os.version", "24H2", source=REG_OS), p("os.build", "26100.2605", source=REG_OS),
        p("os.install_date", "2024-03-02 (UTC)", source=REG_OS), p("os.last_boot", "2026-12-09 08:14:03 UTC", source="GetTickCount64"),
        p("os.uptime", "2 d 3 h 45 min", source="GetTickCount64")]),
    comp("system/computer", "system", "Computer", [
        p("computer.name", "DEMO-PC", source="GetComputerNameExW"),
        p("computer.manufacturer", "Example Systems", source="SMBIOS system information"),
        p("computer.model", "Demo Tower 5", source="SMBIOS system information"),
        p("computer.chassis", "Desktop", source="SMBIOS chassis"),
        p("board.manufacturer", "Example Boards Inc.", source="SMBIOS baseboard"),
        p("board.model", "X570 DEMO WIFI", source="SMBIOS baseboard")]),
    comp("system/firmware", "configuration", "Firmware (BIOS / UEFI)", [
        p("firmware.mode", "UEFI", source="GetFirmwareType"), p("bios.vendor", "Example Firmware", source="SMBIOS BIOS information"),
        p("bios.version", "2.40", source="SMBIOS BIOS information"), p("bios.date", "2021-06-18", source="SMBIOS BIOS information"),
        p("bios.age_years", 5.5, "years", "SMBIOS BIOS information"), p("smbios.version", "3.3", source="SMBIOS")]),
    comp("system/platform_security", "security", "Platform security", [
        p("security.secure_boot", True, source="Registry: SecureBoot\\State"),
        p("security.tpm_present", True, source="Win32_Tpm"), p("security.tpm_version", "2.0", source="Win32_Tpm")]),
    comp("system/cpu", "processor", "Processor", [
        p("cpu.name", "AMD Ryzen 7 5800X 8-Core Processor", source="Registry: CentralProcessor\\0"),
        p("cpu.vendor", "AuthenticAMD", source="CPUID"), p("cpu.nominal_mhz", 3800, "MHz", "Registry: CentralProcessor\\0"),
        p("cpu.cores", 8, source="GetLogicalProcessorInformationEx"), p("cpu.threads", 16, source="GetLogicalProcessorInformationEx")]),
    comp("system/memory", "memory", "Memory", [
        p("memory.installed_gib", 32.0, "GiB", "GetPhysicallyInstalledSystemMemory"), p("memory.usable_gib", 31.9, "GiB", "GlobalMemoryStatusEx"),
        p("memory.available_gib", 18.4, "GiB", "GlobalMemoryStatusEx"), p("memory.load_pct", 42, "%", "GlobalMemoryStatusEx"),
        p("memory.slots_total", 4, source="SMBIOS type 16"), p("memory.slots_populated", 2, source="SMBIOS type 17"),
        p("memory.type", "DDR4", source="SMBIOS type 17"), p("memory.rated_mhz", 3200, "MT/s", "SMBIOS type 17"),
        p("memory.configured_mhz", 3200, "MT/s", "SMBIOS type 17")]),
    comp("cpu/processor", "processor", "Processor", [
        p("cpu.name", "AMD Ryzen 7 5800X 8-Core Processor", source="CPUID"), p("cpu.cores", 8, source="GetLogicalProcessorInformationEx"),
        p("cpu.threads", 16, source="GetLogicalProcessorInformationEx"), p("cpu.base_mhz", 3800, "MHz", "CallNtPowerInformation"),
        p("cpu.max_boost_mhz", 4700, "MHz", "CPUID leaf 16h"), p("cpu.effective_mhz", 4412, "MHz", "Performance counters"),
        p("cpu.utilization_pct", 9.8, "%", "Performance counters"), p("cpu.thermal_throttling_observed", False, source="Performance counters"),
        na("cpu.temperature_c", "reading the processor's temperature sensor requires a kernel driver, which this program never installs", "°C", "Not measured")]),
    comp("cpu/acpi-zone", "thermal", "Motherboard ACPI thermal zone (not the CPU die)", [
        p("acpi.zone_temperature_c", 34.8, "°C", "WMI ROOT\\WMI MSAcpi_ThermalZoneTemperature")]),
    comp("memory/module/0", "memory", "Module DIMM_A2", [
        p("memory.module_slot", "DIMM_A2", source="SMBIOS type 17"), p("memory.module_manufacturer", "Example Memory", source="SMBIOS type 17"),
        p("memory.module_size_gib", 16.0, "GiB", "SMBIOS type 17"), p("memory.module_rated_mts", 3200, "MT/s", "SMBIOS type 17"),
        p("memory.module_configured_mts", 3200, "MT/s", "SMBIOS type 17")]),
    comp("memory/module/1", "memory", "Module DIMM_B2", [
        p("memory.module_slot", "DIMM_B2", source="SMBIOS type 17"), p("memory.module_manufacturer", "Example Memory", source="SMBIOS type 17"),
        p("memory.module_size_gib", 16.0, "GiB", "SMBIOS type 17"), p("memory.module_rated_mts", 3200, "MT/s", "SMBIOS type 17"),
        p("memory.module_configured_mts", 3200, "MT/s", "SMBIOS type 17")]),
    comp("memory/commit", "memory", "Commit and page file", [
        p("memory.commit_used_gib", 21.6, "GiB", "GetPerformanceInfo"), p("memory.commit_limit_gib", 36.9, "GiB", "GetPerformanceInfo"),
        p("memory.commit_peak_gib", 30.2, "GiB", "GetPerformanceInfo"), p("memory.commit_peak_pct", 81.8, "%", "GetPerformanceInfo"),
        p("memory.pagefile_config", "Automatic (Windows manages all drives)", source="Registry: Memory Management")]),
    comp("storage/disk-demo0", "storage", "Disk 0: Example NVMe SSD 1TB", [
        p("disk.number", 0), p("disk.model", "Example NVMe SSD 1TB", source="IOCTL_STORAGE_QUERY_PROPERTY"),
        p("disk.serial_masked", "************0001", source="Masked to the last 4 characters"), p("disk.bus_type", "NVMe"),
        p("disk.media_type", "NVMe"), p("disk.capacity_gb", 1000.2, "GB"), p("disk.temperature_c", 44, "°C", NVME),
        p("nvme.critical_warning", 0, source=NVME), p("nvme.available_spare_pct", 100, "%", NVME),
        p("nvme.percentage_used", 12, "%", NVME), p("nvme.media_errors", 0, source=NVME),
        p("nvme.power_on_hours", 9874, "h", NVME), p("nvme.power_cycles", 1432, source=NVME),
        p("nvme.unsafe_shutdowns", 21, source=NVME), p("nvme.data_read_gb", 61234.5, "GB", NVME),
        p("nvme.data_written_gb", 48120.7, "GB", NVME)]),
    comp("storage/disk-demo1", "storage", "Disk 1: Example HDD 4TB", [
        p("disk.number", 1), p("disk.model", "Example HDD 4TB", source="IOCTL_STORAGE_QUERY_PROPERTY"),
        p("disk.serial_masked", "************0002", source="Masked to the last 4 characters"), p("disk.bus_type", "SATA"),
        p("disk.media_type", "HDD"), p("disk.capacity_gb", 4000.8, "GB"), p("disk.temperature_c", 38, "°C", ATA),
        p("ata.reallocated_sectors", 24, source=ATA), p("ata.pending_sectors", 0, source=ATA),
        p("ata.crc_errors", 0, source=ATA), p("ata.power_on_hours", 31502, "h", ATA), p("ata.power_cycles", 2210, source=ATA)]),
    comp("storage/disk-demo2", "storage", "Disk 2", [
        p("disk.number", 2), na("disk.model", "The drive reported no model name", source="IOCTL_STORAGE_QUERY_PROPERTY"),
        p("disk.bus_type", "USB"), p("disk.media_type", "SSD"), p("disk.capacity_gb", 500.1, "GB"),
        na("disk.health_data", "The USB enclosure did not pass the drive's health data through (SAT pass-through refused). This says nothing about the drive itself.", source=ATA)]),
    comp("storage/volume/C:\\", "storage", "Volume C: (Windows)", [
        p("volume.mount_points", "C:\\"), p("volume.label", "Windows"), p("volume.file_system", "NTFS"),
        p("volume.capacity_gb", 999.5, "GB", "GetDiskFreeSpaceExW"), p("volume.free_gb", 412.8, "GB", "GetDiskFreeSpaceExW"),
        p("volume.free_pct", 41.3, "%", "GetDiskFreeSpaceExW"), p("volume.disks", "Disk 0", source="IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS")]),
    comp("storage/volume/D:\\", "storage", "Volume D: (Games)", [
        p("volume.mount_points", "D:\\"), p("volume.label", "Games"), p("volume.file_system", "NTFS"),
        p("volume.capacity_gb", 4000.6, "GB", "GetDiskFreeSpaceExW"), p("volume.free_gb", 236.0, "GB", "GetDiskFreeSpaceExW"),
        p("volume.free_pct", 5.9, "%", "GetDiskFreeSpaceExW"), p("volume.disks", "Disk 1", source="IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS")]),
    comp("gpu/0", "graphics", "Example GeForce RTX 3070", [
        p("gpu.name", "Example GeForce RTX 3070", source="DXGI"), p("gpu.vendor", "NVIDIA", source="PCI vendor id"),
        p("gpu.dedicated_memory_mb", 8192, "MB", "DXGI"), p("gpu.driver_version", "32.0.15.6614", source="SetupAPI"),
        p("gpu.nvidia_driver_version", "566.14", source="NVIDIA NVML"), p("gpu.driver_date", "2026-08-20", source="SetupAPI"),
        p("gpu.temperature_c", 52, "°C", "NVIDIA NVML"), p("gpu.temperature_slowdown_c", 93, "°C", "NVIDIA NVML"),
        p("gpu.fan_percent", 38, "%", "NVIDIA NVML"), p("gpu.power_w", 41.5, "W", "NVIDIA NVML"),
        p("gpu.pcie_link_width", 16, source="SetupAPI"), p("gpu.pcie_max_link_width", 16, source="SetupAPI")]),
    comp("events", "stability", "Event log", [
        p("events.window_days", 30, "days", "Scan settings"), p("events.history_days", 90, "days", "Scan settings"),
        p("events.whea_hardware_errors", 0, source=EVT), p("events.whea_corrected_errors", 0, source=EVT),
        p("events.bugchecks", 1, source=EVT), p("events.bugchecks.last_seen", "2026-11-28 21:40:12 UTC", source=EVT),
        p("events.bugchecks.stop_codes", "0x0000001A (MEMORY_MANAGEMENT)", source="Crash dump header"),
        p("events.unexpected_shutdowns", 0, source=EVT), p("events.disk_errors", 0, source=EVT),
        p("events.filesystem_corruption", 0, source=EVT), p("events.gpu_driver_resets", 0, source=EVT),
        p("events.app_crashes", 4, source="Application event log"), p("events.app_hangs", 1, source="Application event log"),
        p("events.reliability_index", 6.8, source="Win32_ReliabilityStabilityMetrics")]),
    comp("events/incident/1", "stability", "Blue screen", [
        p("time", "2026-11-28 21:40:12 UTC", source=EVT), p("provider", "Microsoft-Windows-WER-SystemErrorReporting", source=EVT),
        p("event_id", 1001, source=EVT), p("summary", "The computer restarted after a bug check (blue screen)", source=EVT)]),
    comp("lifetime/uptime", "system", "Uptime", [
        p("lifetime.uptime_h", 51.8, "h", "GetTickCount64"), p("lifetime.awake_since_start_h", 44.2, "h", "QueryUnbiasedInterruptTime"),
        p("lifetime.fast_startup", False, source="Registry: HiberbootEnabled"),
        p("lifetime.last_power_on", "2026-12-09 08:13:51 UTC", source=EVT),
        p("lifetime.last_power_on_kind", "Full start (cold boot or restart)", source=EVT)]),
    comp("lifetime/history", "system", "Power-on history (System event log)", [
        p("lifetime.log_since", "2025-09-14 07:02:11 UTC", source=EVT), p("lifetime.log_days", 453.0, "days", EVT),
        p("lifetime.awake_h", 3920.4, "h", EVT), p("lifetime.awake_per_day_h", 8.7, "h", EVT),
        p("lifetime.boots", 402, source=EVT), p("lifetime.cold_boots", 402, source=EVT), p("lifetime.fast_boots", 0, source=EVT),
        p("lifetime.resumes", 133, source=EVT), p("lifetime.unexpected_shutdowns", 2, source=EVT)]),
    comp("lifetime/gpu/0", "graphics", "Example GeForce RTX 3070", [
        p("lifetime.device_first_installed", "2024-03-02", source="DEVPKEY_Device_FirstInstallDate"),
        p("lifetime.gpu_on_hours_estimate", 3920.4, "h", "Estimate: Windows awake time (System event log) since the card was installed"),
        p("lifetime.estimate_from", "2025-09-14", source="Estimate"),
        p("lifetime.estimate_note", "Only since 2025-09-14, where the System log begins; the card was installed earlier, so it has run longer.", source="Estimate")]),
    comp("lifetime/monitor/0", "system", "DEMO27Q", [
        p("lifetime.monitor_maker", "XMP", source="Monitor EDID"), p("lifetime.monitor_model", "DEMO27Q", source="Monitor EDID"),
        p("lifetime.monitor_made", "week 41 of 2023", source="Monitor EDID"),
        p("lifetime.device_first_installed", "2024-03-02", source="DEVPKEY_Device_FirstInstallDate")]),
    comp("battery/none", "battery", "Battery", [p("battery.present", False, source="GetSystemPowerStatus")]),
]


def f(rule, category, status, subject, title, explanation, recommendation="", evidence=(), tags=()):
    return {"ruleId": rule, "category": category, "status": status, "tags": list(tags), "subject": subject, "title": title,
            "explanation": explanation, "recommendation": recommendation,
            "evidence": [{"source": s, "detail": d} for s, d in evidence]}


UNAV = "This check could not run, so nothing is claimed about it either way. Reason: "

findings = [
    f("system.os", "system", "info", "Operating system", "Windows 11 Pro 24H2, build 26100.2605",
      "This is the Windows installation the check-up ran on. It was installed on 2024-03-02 (UTC); upgrades keep the original date.",
      evidence=[(REG_OS, "ProductName/EditionID/DisplayVersion/CurrentBuildNumber/UBR")]),
    f("system.cpu", "processor", "info", "Processor", "AMD Ryzen 7 5800X 8-Core Processor, 8 cores / 16 threads",
      "The processor this check-up ran on.", evidence=[("CPUID", "cpu.cores = 8, cpu.threads = 16")]),
    f("storage.ata.reallocated-sectors", "storage", "confirmed", "Disk 1: Example HDD 4TB", "Reallocated sectors: 24",
      "The drive has replaced 24 damaged sectors with spare ones. This is a sign of wear or damage, and the count often grows.",
      "Back up the data on this drive and plan to replace it.", [(ATA, "ata.reallocated_sectors = 24")], ["wear", "maintenance"]),
    f("storage.nvme.percentage-used", "storage", "ok", "Disk 0: Example NVMe SSD 1TB", "SSD wear is low (12 % of rated endurance used)",
      "The drive estimates that most of its rated write endurance is still available.", evidence=[(NVME, "nvme.percentage_used = 12 %")], tags=["wear"]),
    f("storage.temperature", "storage", "ok", "Disk 0: Example NVMe SSD 1TB", "Drive temperature is normal (44 °C)",
      "The drive is within its normal operating range.", evidence=[(NVME, "disk.temperature_c = 44 °C")]),
    f("storage.temperature", "storage", "ok", "Disk 1: Example HDD 4TB", "Drive temperature is normal (38 °C)",
      "The drive is within its normal operating range.", evidence=[(ATA, "disk.temperature_c = 38 °C")]),
    f("storage.health-data", "storage", "unavailable", "Disk 2", "Drive health (SMART): could not be verified",
      UNAV + "The USB enclosure did not pass the drive's health data through (SAT pass-through refused). This says nothing about the drive itself.",
      evidence=[(ATA, "disk.health_data = Unavailable")]),
    f("storage.volume.free-space", "storage", "possible", "Volume D: (Games)", "Low free space (5.9 % free)",
      "Less than 10 % of the volume is free. Windows and programs slow down and updates can fail when a drive is nearly full.",
      "Free up space: empty the Recycle Bin, remove programs or games you no longer use, or move large files to another drive.",
      [("GetDiskFreeSpaceExW", "volume.free_pct = 5.9 %"), ("GetDiskFreeSpaceExW", "volume.free_gb = 236 GB")], ["maintenance"]),
    f("storage.volume.free-space", "storage", "ok", "Volume C:", "Enough free space (41.3 % free)",
      "The volume has comfortable headroom.", evidence=[("GetDiskFreeSpaceExW", "volume.free_pct = 41.3 %")], tags=["maintenance"]),
    f("memory.commit", "memory", "ok", "Commit and page file", "Memory use is comfortable (59 % of the commit limit)",
      "Programs have room to allocate more memory.", evidence=[("GetPerformanceInfo", "memory.commit_used_gib = 21.6 GiB")]),
    f("memory.speed-below-rated", "memory", "ok", "Memory speed", "Memory runs at its rated 3200 MT/s",
      "The modules run at the speed they report.", evidence=[("SMBIOS type 17", "memory.configured_mhz = 3200 MT/s")]),
    f("memory.diagnostic-errors", "memory", "unavailable", "Windows Memory Diagnostic", "Memory diagnostic result: could not be verified",
      UNAV + "No Windows Memory Diagnostic result was found in the System event log.", evidence=[(EVT, "MemoryDiagnostics-Results: none")]),
    f("cpu.temperature", "processor", "unavailable", "AMD Ryzen 7 5800X 8-Core Processor", "Processor temperature could not be read",
      "Nothing was guessed. The processor's own temperature sensor can only be read from kernel mode, which needs a kernel driver; this program never installs or ships one.",
      "Use the motherboard vendor's tool or the BIOS/UEFI hardware monitor to see it."),
    f("cpu.thermal-throttling", "processor", "ok", "AMD Ryzen 7 5800X 8-Core Processor", "No thermal throttling observed",
      "The processor was not slowed down by heat during the check.", evidence=[("Performance counters", "cpu.thermal_throttling_observed = No")]),
    f("gpu.temperature", "graphics", "ok", "Example GeForce RTX 3070", "GPU temperature is normal (52 °C)",
      "Well below the card's slowdown temperature.", evidence=[("NVIDIA NVML", "gpu.temperature_c = 52 °C")]),
    f("gpu.driver-age", "graphics", "ok", "Example GeForce RTX 3070", "The graphics driver is recent (113 days old)",
      "Recent drivers include current fixes.", evidence=[("SetupAPI", "gpu.driver_date = 2026-08-20")]),
    f("stability.bugchecks", "stability", "possible", "Event log", "1 blue screen(s) in the last 30 days",
      "Windows stopped with a blue screen (stop code 0x0000001A, MEMORY_MANAGEMENT). One alone can be a fluke; repeated ones point to drivers, memory or overheating.",
      "Note the stop code. Update chipset and graphics drivers, undo any overclock, and test the memory if it happens again.",
      [(EVT, "events.bugchecks = 1"), ("Crash dump header", "events.bugchecks.stop_codes = 0x0000001A (MEMORY_MANAGEMENT)"), (EVT, "2026-11-28 21:40:12 UTC")]),
    f("stability.unexpected-shutdowns", "stability", "ok", "Event log", "No unexpected shutdowns in the last 30 days",
      "Windows recorded no sudden power-offs.", evidence=[(EVT, "events.unexpected_shutdowns = 0")]),
    f("stability.whea", "stability", "ok", "Event log", "No hardware errors reported (WHEA)",
      "The processor, memory and motherboard reported no hardware errors.", evidence=[(EVT, "events.whea_hardware_errors = 0")]),
    f("stability.app-crashes", "stability", "info", "Event log", "4 program crash(es) in the last 30 days",
      "Programs crash now and then; only repeated crashes of the same program point to a problem with it.",
      evidence=[("Application event log", "events.app_crashes = 4")]),
    f("os.pending-reboot", "os-integrity", "possible", "Pending restart", "Windows is waiting for a restart",
      "Updates or changes are not finished until the PC restarts.", "Restart the PC (Start > Power > Restart).",
      [("Registry: Component Based Servicing\\RebootPending", "present")], ["maintenance"]),
    f("os.component-store", "os-integrity", "unavailable", "Component store and system files", "Windows component store: could not be verified",
      UNAV + "Requires administrator rights (Tools > Restart as Administrator).", evidence=[("DISM API", "DismCheckImageHealth = Unavailable")]),
    f("os.update-age", "os-integrity", "ok", "Windows Update", "Windows updates were installed 9 days ago",
      "Windows is receiving its regular updates.", evidence=[("Windows Update history", "2026-12-02")]),
    f("security.antivirus", "security", "ok", "Antivirus", "Microsoft Defender Antivirus is on and up to date",
      "Real-time protection is active.", evidence=[("Security Center", "productState = on, up to date")], tags=["security"]),
    f("security.firewall", "security", "ok", "Windows Firewall", "The firewall is on for all network profiles",
      "Incoming connections are filtered.", evidence=[("INetFwPolicy2", "Domain/Private/Public = on")], tags=["security"]),
    f("security.secure-boot", "security", "ok", "Platform security", "Secure Boot is on",
      "The firmware checks the boot loader's signature.", evidence=[("Registry: SecureBoot\\State", "UEFISecureBootEnabled = 1")], tags=["security"]),
    f("config.bios-age", "configuration", "info", "Firmware (BIOS / UEFI)", "The firmware (BIOS/UEFI) is 5.5 years old",
      "Manufacturers publish firmware updates for stability, security and compatibility. Age alone does not mean a problem, and this program cannot tell whether an update exists.",
      "Look at the computer or motherboard maker's support page for firmware updates.",
      [("SMBIOS BIOS information", "bios.age_years = 5.5 years")], ["maintenance"]),
    f("config.startup-programs", "configuration", "possible", "Startup programs", "18 programs start with Windows",
      "Many programs starting with Windows slow down sign-in and use memory in the background.",
      "Open Task Manager > Startup apps and disable the ones you do not need right away.",
      [("Registry Run keys, Startup folders, logon tasks", "config.startup_count = 18")], ["bottleneck"]),
    f("devices.driver-unsigned", "configuration", "possible", "Example Virtual Controller", "Windows reports this driver as not digitally signed",
      "Windows cannot confirm who made this driver. Keep it only if you trust the software that installed it.",
      "If you do not recognise it, uninstall the program that installed it.",
      [("Win32_PnPSignedDriver", "IsSigned = false")], ["security"]),
    f("coverage.collector", "processor", "unavailable", "Processor", "Processor ran only in part",
      UNAV + "Not available: processor temperature. See the Processor tab for the reasons.", evidence=[("Collector", "cpu: partial")]),
    f("lifetime.history", "system", "info", "Power-on history", "Awake at least 3920.4 h in the last 453 days (402 starts, 133 resumes)",
      "Counted from the start, sleep and shutdown events in the System event log, which only goes back to 2025-09-14 on this PC. Time asleep, hibernated or switched off is not counted.",
      evidence=[(EVT, "402 full starts, 0 Fast Startup starts, 133 resumes since 2025-09-14 07:02:11 UTC")]),
]

ORDER = ["system", "processor", "memory", "storage", "graphics", "battery", "thermal", "stability", "os-integrity", "security",
         "configuration", "performance"]


def summary():
    totals = {"confirmed": 0, "possible": 0, "unavailable": 0, "ok": 0}
    cats = []
    rank = {"ok": 1, "unavailable": 2, "possible": 3, "confirmed": 4}
    for c in ORDER:
        mine = [x for x in findings if x["category"] == c]
        row = {"category": c, "checked": bool(mine), "worst": None, "confirmed": 0, "possible": 0, "unavailable": 0, "ok": 0}
        for x in mine:
            if x["status"] in totals:
                row[x["status"]] += 1
                if row["worst"] is None or rank[x["status"]] > rank[row["worst"]]:
                    row["worst"] = x["status"]
        for k in totals:
            totals[k] += row[k]
        cats.append(row)
    return {"totals": totals, "categories": cats}


report = {
    "schemaVersion": 1,
    "format": "pc-health-check-report",
    "tool": {"name": "PC Health Check", "version": "0.2.2"},
    "machine": {"name": "DEMO-PC"},
    "run": {"startedUtc": utc(STARTED_MS), "finishedUtc": utc(FINISHED_MS), "startedUnixMs": STARTED_MS,
            "finishedUnixMs": FINISHED_MS, "elevated": False},
    "summary": summary(),
    "components": components,
    "findings": findings,
    "collectors": [
        {"id": "system.overview", "name": "System overview", "outcome": "completed", "durationMs": 2, "message": ""},
        {"id": "cpu", "name": "Processor", "outcome": "partial", "durationMs": 3981, "message": "Not available: processor temperature."},
        {"id": "memory", "name": "Memory", "outcome": "completed", "durationMs": 140, "message": ""},
        {"id": "storage", "name": "Storage", "outcome": "partial", "durationMs": 912, "message": "Disk 2: health data not passed through by the USB enclosure."},
        {"id": "gpu", "name": "Graphics", "outcome": "completed", "durationMs": 388, "message": ""},
        {"id": "stability.events", "name": "Stability history", "outcome": "completed", "durationMs": 4120, "message": ""},
        {"id": "os.security", "name": "Windows integrity and security", "outcome": "completed", "durationMs": 1210, "message": ""},
        {"id": "system.lifetime", "name": "Uptime and lifetime", "outcome": "completed", "durationMs": 802, "message": ""},
    ],
}

OUT.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
