#include "core/compare/metric_policy.h"

#include "core/gpu/labels.h"
#include "core/os/labels.h"
#include "core/overview/labels.h"
#include "core/power/labels.h"

namespace pchc::compare {
namespace {

using G = Group;
using T = Trend;

constexpr MetricPolicy kPolicies[] = {
    // --- Wear -------------------------------------------------------------------------------
    {L"nvme.percentage_used", L"NVMe wear (percentage used)", G::Wear, T::HigherIsWorse, 1, true, false, false, 14, Lifetime::UsedPercent},
    {L"ata.ssd_life_remaining_pct", L"SSD life remaining", G::Wear, T::LowerIsWorse, 1, false, false, false, 14, Lifetime::RemainingPercent},
    {L"nvme.available_spare_pct", L"NVMe spare capacity", G::Wear, T::LowerIsWorse, 1},
    {L"battery.wear_pct", L"Battery wear", G::Wear, T::HigherIsWorse, 1, false, false, false, 14},
    {L"battery.full_charge_capacity_mwh", L"Battery full-charge capacity", G::Wear, T::LowerIsWorse, 500},
    {L"battery.design_capacity_mwh", L"Battery design capacity", G::Hardware, T::Neutral},
    // --- Error counters ---------------------------------------------------------------------
    {L"ata.reallocated_sectors", L"Reallocated sectors", G::Errors, T::HigherIsWorse, 1, true},
    {L"ata.pending_sectors", L"Pending sectors", G::Errors, T::HigherIsWorse, 1},
    {L"ata.offline_uncorrectable", L"Offline uncorrectable sectors", G::Errors, T::HigherIsWorse, 1},
    {L"ata.reported_uncorrectable", L"Reported uncorrectable errors", G::Errors, T::HigherIsWorse, 1, true},
    {L"ata.crc_errors", L"Interface CRC errors", G::Errors, T::HigherIsWorse, 1, true},
    {L"ata.failing_attributes", L"SMART attributes failing", G::Errors, T::HigherIsWorse, 1},
    {L"nvme.media_errors", L"NVMe media and integrity errors", G::Errors, T::HigherIsWorse, 1, true},
    {L"nvme.error_log_entries", L"NVMe error log entries", G::Errors, T::HigherIsWorse, 1, true},
    {L"nvme.unsafe_shutdowns", L"NVMe unsafe shutdowns", G::Errors, T::HigherIsWorse, 1, true},
    {L"nvme.critical_temp_minutes", L"Time above critical temperature", G::Errors, T::HigherIsWorse, 1, true},
    {L"nvme.warning_temp_minutes", L"Time above warning temperature", G::Errors, T::HigherIsWorse, 1, true},
    {L"gpu.ecc_corrected_aggregate", L"GPU ECC corrected errors (lifetime)", G::Errors, T::HigherIsWorse, 1, true},
    {L"gpu.ecc_uncorrected_aggregate", L"GPU ECC uncorrected errors (lifetime)", G::Errors, T::HigherIsWorse, 1, true},
    {L"memory.diagnostic_errors", L"Memory diagnostic errors", G::Errors, T::HigherIsWorse, 1},
    {L"os.sfc_unrepaired_files", L"System files SFC could not repair", G::Errors, T::HigherIsWorse, 1},
    {L"os.update_failures_30d", L"Failed Windows updates (30 days)", G::Errors, T::HigherIsWorse, 1},
    {L"devices.problem_count", L"Devices with problems", G::Errors, T::HigherIsWorse, 1},
    {L"events.app_crashes", L"Application crashes", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.app_hangs", L"Application hangs", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.bugchecks", L"Blue screens (bug checks)", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.disk_errors", L"Disk errors", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.filesystem_corruption", L"File system corruption events", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.gpu_driver_resets", L"GPU driver resets", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.unexpected_shutdowns", L"Unexpected shutdowns", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.whea_corrected_errors", L"WHEA corrected hardware errors", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.whea_hardware_errors", L"WHEA fatal hardware errors", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"events.reliability_index", L"Windows reliability index", G::Errors, T::LowerIsWorse, 0.5},
    {L"events.window_days", L"Event counting window", G::Live},
    {L"events.history_days", L"Event history available", G::Live},
    {L"events.listed_note", L"", G::Live, T::Neutral, 0, false, false, false, 0, Lifetime::None, true},
    {L"service.crash_events", L"Service crashes", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"service.start_failures", L"Service start failures", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"services.events_recent", L"Service failure events", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"service.event_days", L"Service event window", G::Live},
    // Adapter counters restart at boot, so a lower value means a restart, not a different adapter.
    {L"adapter.errors", L"Network packet errors (since boot)", G::Errors, T::HigherIsWorse, 1, true},
    {L"adapter.discards", L"Network packets discarded (since boot)", G::Errors, T::HigherIsWorse, 1, true},
    {L"adapter.driver_resets", L"Network adapter resets", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"adapter.link_lost", L"Network link losses", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"network.events_recent", L"Network driver events", G::Errors, T::HigherIsWorse, 1, false, false, true},
    {L"adapter.event_days", L"Network event window", G::Live},
    {L"adapter.packets", L"Network packets (since boot)", G::Live},
    {L"adapter.in_bytes", L"Network data received (since boot)", G::Live},
    {L"adapter.out_bytes", L"Network data sent (since boot)", G::Live},
    {L"adapter.error_pct", L"Share of packets in error", G::Live},
    {L"adapter.discard_pct", L"Share of packets discarded", G::Live},
    {L"wifi.signal_quality", L"Wi-Fi signal quality", G::Live},
    {L"wifi.signal_dbm", L"Wi-Fi signal strength", G::Live},
    {L"wifi.rx_mbps", L"Wi-Fi receive link rate", G::Live},
    {L"wifi.tx_mbps", L"Wi-Fi transmit link rate", G::Live},
    {L"services.total", L"Services checked", G::Live},
    {L"services.running", L"Running services", G::Live},
    // --- Temperatures (they follow load and room temperature, so only large moves count) -----
    {L"disk.temperature_c", L"Drive temperature", G::Temperature, T::HigherIsWorse, 10},
    {L"cpu.temperature_c", L"CPU temperature", G::Temperature, T::HigherIsWorse, 10},
    {L"gpu.temperature_c", L"GPU temperature", G::Temperature, T::HigherIsWorse, 10},
    {L"acpi.zone_temperature_c", L"ACPI thermal zone temperature", G::Temperature, T::HigherIsWorse, 10},
    // --- Free space -------------------------------------------------------------------------
    {L"volume.free_pct", L"Free space", G::Space, T::LowerIsWorse, 5},
    {L"volume.free_gb", L"Free space (GB)", G::Space, T::LowerIsWorse, 10},
    {L"volume.free_bytes", L"", G::Space, T::Neutral, 0, false, false, false, 0, Lifetime::None, true},
    {L"volume.size_bytes", L"", G::Hardware, T::Neutral, 0, false, false, false, 0, Lifetime::None, true},
    {L"volume.capacity_gb", L"Volume capacity", G::Hardware},
    {L"disk.size_bytes", L"", G::Hardware, T::Neutral, 0, false, false, false, 0, Lifetime::None, true},
    {L"disk.capacity_gb", L"Drive capacity", G::Hardware},
    {L"nvme.data_units_read", L"", G::Usage, T::Neutral, 0, false, false, false, 0, Lifetime::None, true},
    {L"nvme.data_units_written", L"", G::Usage, T::Neutral, 0, false, false, false, 0, Lifetime::None, true},
    // --- Usage counters (growth is expected; only inconsistencies are flagged) --------------
    {L"ata.power_on_hours", L"Power-on hours", G::Usage, T::Neutral, 0, true, true},
    {L"nvme.power_on_hours", L"Power-on hours", G::Usage, T::Neutral, 0, true, true},
    {L"ata.power_cycles", L"Power cycles", G::Usage, T::Neutral, 0, true},
    {L"nvme.power_cycles", L"Power cycles", G::Usage, T::Neutral, 0, true},
    {L"nvme.data_written_gb", L"Data written", G::Usage, T::Neutral, 0, true, false, false, 7},
    {L"nvme.data_read_gb", L"Data read", G::Usage, T::Neutral, 0, true},
    {L"ata.host_written_gb", L"Host data written", G::Usage, T::Neutral, 0, true, false, false, 7},
    {L"ata.host_read_gb", L"Host data read", G::Usage, T::Neutral, 0, true},
    {L"battery.cycle_count", L"Battery charge cycles", G::Usage, T::Neutral, 0, true},
    // --- Versions, drivers and firmware ------------------------------------------------------
    {L"os.build", L"Windows build", G::Software},
    {L"os.version", L"Windows version", G::Software},
    {L"os.edition", L"Windows edition", G::Software},
    {L"os.name", L"Windows", G::Software},
    {L"os.install_date", L"Windows install date", G::Software},
    {L"bios.version", L"BIOS version", G::Software},
    {L"bios.date", L"BIOS date", G::Software},
    {L"bios.vendor", L"BIOS vendor", G::Software},
    {L"smbios.version", L"SMBIOS version", G::Software},
    {L"cpu.microcode", L"CPU microcode", G::Software},
    {L"disk.firmware", L"Drive firmware", G::Software},
    {L"driver.version", L"Driver version", G::Software},
    {L"driver.date", L"Driver date", G::Software},
    {L"driver.provider", L"Driver provider", G::Software},
    {L"driver.inf", L"Driver INF", G::Software},
    {L"gpu.driver_version", L"Graphics driver version", G::Software},
    {L"gpu.nvidia_driver_version", L"NVIDIA driver version", G::Software},
    {L"gpu.driver_date", L"Graphics driver date", G::Software},
    {L"gpu.driver_provider", L"Graphics driver provider", G::Software},
    {L"os.last_update_date", L"Last Windows update", G::Live},
    {L"os.last_update_title", L"Last Windows update (name)", G::Live},
    {L"security.defender_signature_version", L"Defender signature version", G::Live},
    // --- Hardware identity -------------------------------------------------------------------
    {L"cpu.name", L"Processor", G::Hardware},
    {L"cpu.cores", L"CPU cores", G::Hardware},
    {L"cpu.threads", L"CPU threads", G::Hardware},
    {L"gpu.name", L"Graphics adapter", G::Hardware},
    {L"gpu.dedicated_memory_mb", L"Dedicated video memory", G::Hardware},
    {L"disk.model", L"Drive model", G::Hardware},
    {L"memory.installed_gib", L"Installed memory", G::Hardware},
    {L"memory.modules_installed", L"Memory modules installed", G::Hardware},
    {L"memory.module_size_gib", L"Module size", G::Hardware},
    {L"memory.module_part_number", L"Module part number", G::Hardware},
    {L"memory.module_manufacturer", L"Module manufacturer", G::Hardware},
    {L"memory.module_type", L"Module type", G::Hardware},
    {L"memory.module_rated_mts", L"Module rated speed", G::Hardware},
    {L"memory.module_configured_mts", L"Module configured speed", G::Hardware},
    {L"computer.model", L"Computer model", G::Hardware},
    {L"computer.manufacturer", L"Computer manufacturer", G::Hardware},
    {L"board.model", L"Motherboard", G::Hardware},
    {L"board.manufacturer", L"Motherboard maker", G::Hardware},
    // --- Live readings: different on every run, never highlighted ---------------------------
    {L"os.uptime", L"Uptime", G::Live},
    {L"os.last_boot", L"Last boot", G::Live},
    {L"os.days_since_last_update", L"Days since the last update", G::Live},
    {L"os.update_history_entries", L"Update history entries", G::Live},
    {L"os.sfc_last_run", L"SFC last run", G::Live},
    {L"os.dism_last_scan", L"DISM last scan", G::Live},
    {L"memory.diagnostic_last_run", L"Memory diagnostic last run", G::Live},
    {L"memory.available_gib", L"Available memory", G::Live},
    {L"memory.load_pct", L"Memory load", G::Live},
    {L"memory.commit", L"Commit charge", G::Live},
    {L"memory.commit_used_gib", L"Commit charge", G::Live},
    {L"memory.commit_pct", L"Commit charge (percent)", G::Live},
    {L"memory.commit_peak_gib", L"Peak commit charge", G::Live},
    {L"memory.commit_peak_pct", L"Peak commit charge (percent)", G::Live},
    {L"memory.pagefile_usage", L"Page file usage", G::Live},
    {L"cpu.utilization_pct", L"CPU utilisation", G::Live},
    {L"cpu.effective_mhz", L"CPU effective clock", G::Live},
    {L"cpu.performance_limit_pct", L"CPU performance limit", G::Live},
    {L"cpu.thermal_throttling_observed", L"Thermal throttling observed", G::Live},
    {L"gpu.clock_graphics_mhz", L"GPU clock", G::Live},
    {L"gpu.clock_memory_mhz", L"GPU memory clock", G::Live},
    {L"gpu.fan_percent", L"GPU fan", G::Live},
    {L"gpu.power_w", L"GPU power", G::Live},
    {L"gpu.utilization_percent", L"GPU utilisation", G::Live},
    {L"gpu.memory_controller_utilization_percent", L"GPU memory controller utilisation", G::Live},
    {L"gpu.nvml_memory_used_mb", L"GPU memory in use", G::Live},
    {L"gpu.vram_used_mb", L"GPU memory used by this tool (older reports)", G::Live},
    {L"gpu.vram_budget_mb", L"GPU memory budget", G::Live},
    {L"gpu.performance_state", L"GPU performance state", G::Live},
    {L"gpu.throttling", L"GPU throttling", G::Live},
    {L"gpu.clocks_event_reasons", L"GPU clock event reasons", G::Live},
    {L"gpu.clocks_event_reasons_text", L"GPU clock event reasons", G::Live},
    {L"gpu.pcie_link_speed", L"PCIe link speed", G::Live},
    {L"gpu.pcie_link_width", L"PCIe link width", G::Live},
    {L"net.link_speed_mbps", L"Link speed", G::Live},
    {L"net.connected", L"Connected", G::Live},
    {L"power.on_ac", L"Running on mains power", G::Live},
    {L"battery.charge_pct", L"Battery charge level", G::Live},
    {L"battery.remaining_mwh", L"Battery remaining charge", G::Live},
    {L"battery.rate_mw", L"Battery charge/discharge rate", G::Live},
    {L"battery.voltage_mv", L"Battery voltage", G::Live},
    {L"battery.state", L"Battery state", G::Live},
    {L"battery.power_source", L"Power source", G::Live},
    {L"bios.age_years", L"BIOS age", G::Live},
    {L"driver.age_days", L"Driver age", G::Live},
    {L"gpu.driver_age_days", L"Graphics driver age", G::Live},
    {L"security.defender_signature_age_days", L"Defender signature age", G::Live},
    {L"security.defender_quick_scan", L"Defender last quick scan", G::Live},
    {L"security.defender_full_scan", L"Defender last full scan", G::Live},
};

std::wstring humanize(std::wstring_view key) {
    std::wstring out(key);
    for (wchar_t& c : out)
        if (c == L'_' || c == L'.') c = L' ';
    return out;
}

}  // namespace

const MetricPolicy* findPolicy(std::wstring_view key) {
    for (const MetricPolicy& p : kPolicies)
        if (p.key == key) return &p;
    return nullptr;
}

Group defaultGroup(bool numeric) { return numeric ? Group::Other : Group::Settings; }

std::wstring labelFor(std::wstring_view key) {
    if (const MetricPolicy* p = findPolicy(key); p && !p->label.empty()) return std::wstring(p->label);
    if (const auto s = power::propertyLabel(key); s != key) return std::wstring(s);
    if (const auto s = gpu::propertyLabel(key); s != key) return std::wstring(s);
    if (const auto s = overview::propertyLabel(key); s != key) return std::wstring(s);
    if (const auto s = os::propertyLabel(key); !s.empty() && s != key) return s;
    return humanize(key);
}

const wchar_t* groupTitle(Group g) {
    switch (g) {
        case Group::NewProblems: return L"New and worsened problems";
        case Group::Resolved: return L"Resolved or improved";
        case Group::Hardware: return L"Hardware added, removed or changed";
        case Group::Wear: return L"Wear and capacity";
        case Group::Errors: return L"Error counters and events";
        case Group::Temperature: return L"Temperatures";
        case Group::Space: return L"Free space";
        case Group::Software: return L"Versions, drivers and firmware";
        case Group::Usage: return L"Usage counters";
        case Group::Settings: return L"Settings and other values";
        case Group::OtherFindings: return L"Other finding changes";
        case Group::Other: return L"Other numeric changes";
        case Group::Live: return L"Live readings (differ on every run)";
        case Group::Coverage: return L"Only in one report, or readable in one only";
    }
    return L"";
}

}  // namespace pchc::compare
