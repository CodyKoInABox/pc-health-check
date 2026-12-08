// The fact schema: the property keys collectors write and the rules read.
//
// A *fact* is a `Property` on a `Component`. The rules never talk to Windows; they only
// read these keys. That keeps every judgement testable on Linux with synthetic components,
// and it makes the contract between collectors and rules explicit: a collector that wants
// a rule to apply writes the key with the documented type and unit, or writes
// `Unavailable{reason}` when it could not measure it (the rule then reports "could not
// verify" with that reason instead of silently skipping the check).
//
// A key that is absent means "this collector does not provide the fact": no finding.
#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/model.h"

namespace pchc::rules {

namespace fact {

// --- Storage devices (Component category Storage; one component per physical disk) ------
inline constexpr const wchar_t* kDiskMediaType = L"disk.media_type";  // text: HDD, SSD, NVMe
inline constexpr const wchar_t* kDiskTemperatureC = L"disk.temperature_c";
inline constexpr const wchar_t* kSmartOverallPassed = L"smart.overall_passed";  // bool
// Written only as Unavailable: no health data at all could be read for this drive (USB bridge,
// needs administrator, bus not supported), so none of the rules below has anything to judge.
inline constexpr const wchar_t* kDiskHealthData = L"disk.health_data";

// NVMe SMART / Health Information log (NVM Express base spec, log page 02h).
inline constexpr const wchar_t* kNvmeCriticalWarning = L"nvme.critical_warning";  // int, bit field
inline constexpr const wchar_t* kNvmePercentageUsed = L"nvme.percentage_used";    // int, percent
inline constexpr const wchar_t* kNvmeAvailableSparePct = L"nvme.available_spare_pct";
inline constexpr const wchar_t* kNvmeSpareThresholdPct = L"nvme.available_spare_threshold_pct";
inline constexpr const wchar_t* kNvmeMediaErrors = L"nvme.media_errors";  // int, cumulative
inline constexpr const wchar_t* kNvmeWarningTempC = L"nvme.warning_temp_c";    // from Identify
inline constexpr const wchar_t* kNvmeCriticalTempC = L"nvme.critical_temp_c";  // from Identify

// ATA SMART attributes (raw values; vendors differ in encoding, only these well-known
// counters are interpreted).
inline constexpr const wchar_t* kAtaReallocatedSectors = L"ata.reallocated_sectors";      // ID 5
inline constexpr const wchar_t* kAtaReportedUncorrectable = L"ata.reported_uncorrectable";  // ID 187
inline constexpr const wchar_t* kAtaPendingSectors = L"ata.pending_sectors";              // ID 197
inline constexpr const wchar_t* kAtaOfflineUncorrectable = L"ata.offline_uncorrectable";  // ID 198
inline constexpr const wchar_t* kAtaCrcErrors = L"ata.crc_errors";                        // ID 199
// Names of attributes whose normalized value is at or below the drive's own threshold
// (comma separated; empty text means none).
inline constexpr const wchar_t* kAtaFailingAttributes = L"ata.failing_attributes";
// SATA SSD life remaining, int percent: the normalized value of the vendor's wear attribute
// (Samsung 177, Intel 233, Crucial/Micron 202, Kingston 231), written only for those vendors.
inline constexpr const wchar_t* kAtaSsdLifeRemainingPct = L"ata.ssd_life_remaining_pct";

// --- Volumes (Component category Storage, one per mounted volume) ------------------------
inline constexpr const wchar_t* kVolumeFreePct = L"volume.free_pct";
inline constexpr const wchar_t* kVolumeFreeBytes = L"volume.free_bytes";

// --- Memory (Component category Memory) --------------------------------------------------
inline constexpr const wchar_t* kMemCommitPct = L"memory.commit_pct";  // commit charge / limit
inline constexpr const wchar_t* kMemRatedMhz = L"memory.rated_mhz";            // SMBIOS type 17 Speed
inline constexpr const wchar_t* kMemConfiguredMhz = L"memory.configured_mhz";  // Configured Memory Speed
inline constexpr const wchar_t* kMemDiagnosticErrors = L"memory.diagnostic_errors";  // int, last test
inline constexpr const wchar_t* kMemDiagnosticLastRun = L"memory.diagnostic_last_run";  // text, date of that test

// --- Processor ---------------------------------------------------------------------------
inline constexpr const wchar_t* kCpuThermalThrottling = L"cpu.thermal_throttling_observed";  // bool
// Lowest "% Performance Limit" seen while sampling (100 = not limited). Evidence for the above.
inline constexpr const wchar_t* kCpuPerformanceLimitPct = L"cpu.performance_limit_pct";  // number, percent

// --- Event history (Component id "events", category Stability) ---------------------------
// Counts of events inside the scanned window.
inline constexpr const wchar_t* kEventsWindowDays = L"events.window_days";
inline constexpr const wchar_t* kEventsWhea = L"events.whea_hardware_errors";  // Fatal / uncorrected only.
inline constexpr const wchar_t* kEventsWheaCorrected = L"events.whea_corrected_errors";
inline constexpr const wchar_t* kEventsBugchecks = L"events.bugchecks";
inline constexpr const wchar_t* kEventsUnexpectedShutdowns = L"events.unexpected_shutdowns";
inline constexpr const wchar_t* kEventsDiskErrors = L"events.disk_errors";
inline constexpr const wchar_t* kEventsFsCorruption = L"events.filesystem_corruption";
inline constexpr const wchar_t* kEventsGpuResets = L"events.gpu_driver_resets";
inline constexpr const wchar_t* kEventsAppCrashes = L"events.app_crashes";
inline constexpr const wchar_t* kEventsAppHangs = L"events.app_hangs";
// Reliability Monitor's latest system stability index (1.0 - 10.0, Windows' own score).
inline constexpr const wchar_t* kEventsReliabilityIndex = L"events.reliability_index";
// Optional details for any count key K above: K.count_90d (int), K.first_seen / K.last_seen
// (text), K.recent.N (text, one record each). Rules show them as evidence.

// --- Battery (Component category Battery) ------------------------------------------------
inline constexpr const wchar_t* kBatteryDesignMwh = L"battery.design_capacity_mwh";
inline constexpr const wchar_t* kBatteryFullMwh = L"battery.full_charge_capacity_mwh";
inline constexpr const wchar_t* kBatteryPresent = L"battery.present";            // bool; false = no battery (desktop)
inline constexpr const wchar_t* kBatteryCycleCount = L"battery.cycle_count";     // int, only when the battery reports it
// Battery and power settings (Component category Configuration, id "power/settings").
inline constexpr const wchar_t* kPowerCpuMaxAcPct = L"power.cpu_max_state_ac_pct";  // int, percent
inline constexpr const wchar_t* kPowerFastStartup = L"power.fast_startup";          // bool, HiberbootEnabled

// --- Graphics ----------------------------------------------------------------------------
inline constexpr const wchar_t* kGpuPcieWidth = L"gpu.pcie_link_width";
inline constexpr const wchar_t* kGpuPcieMaxWidth = L"gpu.pcie_max_link_width";
// Vendor-reported (NVML) temperatures and limits, degrees C.
inline constexpr const wchar_t* kGpuTemperatureC = L"gpu.temperature_c";
inline constexpr const wchar_t* kGpuSlowdownTempC = L"gpu.temperature_slowdown_c";
inline constexpr const wchar_t* kGpuShutdownTempC = L"gpu.temperature_shutdown_c";
inline constexpr const wchar_t* kGpuMaxOperatingTempC = L"gpu.temperature_max_operating_c";
// NVML clocks event (throttle) reason bit mask at the time of the scan (int).
inline constexpr const wchar_t* kGpuClocksEventReasons = L"gpu.clocks_event_reasons";
inline constexpr const wchar_t* kGpuEccEnabled = L"gpu.ecc_enabled";  // bool
inline constexpr const wchar_t* kGpuEccUncorrectedAggregate = L"gpu.ecc_uncorrected_aggregate";  // lifetime
inline constexpr const wchar_t* kGpuEccUncorrectedVolatile = L"gpu.ecc_uncorrected_volatile";    // since driver load
inline constexpr const wchar_t* kGpuEccCorrectedAggregate = L"gpu.ecc_corrected_aggregate";
inline constexpr const wchar_t* kGpuDriverAgeDays = L"gpu.driver_age_days";  // from the driver package date
// Display driver resets (TDR) are counted by the stability collector: kEventsGpuResets.

// --- Devices and drivers (Component ids "devices/<hash>", one per present device) -------------
// The class is Windows' device setup class name ("Net", "Display", "USB", "HDC", ...).
inline constexpr const wchar_t* kDeviceClass = L"device.class";  // text
inline constexpr const wchar_t* kDeviceBus = L"device.bus";      // text: PCI, USB, ACPI, ...
// Device Manager problem code from CM_Get_DevNode_Status; 0 = none. Codes: devices/problem_codes.h.
inline constexpr const wchar_t* kDeviceProblemCode = L"device.problem_code";  // int
// Whole days since the driver's INF date; written only for drivers not published by
// Microsoft (inbox drivers carry the date of the Windows build, not of a vendor release).
inline constexpr const wchar_t* kDriverAgeDays = L"driver.age_days";  // int
inline constexpr const wchar_t* kDriverSigned = L"driver.signed";     // bool, as Windows reports it
// Network adapters (physical only; written on the adapter's device component).
inline constexpr const wchar_t* kNetWired = L"net.wired";                    // bool: Ethernet (802.3)
inline constexpr const wchar_t* kNetConnected = L"net.connected";            // bool: link is up
inline constexpr const wchar_t* kNetLinkSpeedMbps = L"net.link_speed_mbps";  // int, negotiated
// Fastest speed the adapter driver offers (from its speed/duplex setting list). Written for
// connected wired adapters only; unavailable when the driver does not list its speeds.
inline constexpr const wchar_t* kNetMaxSpeedMbps = L"net.max_speed_mbps";
inline constexpr const wchar_t* kNetDuplex = L"net.duplex";  // text: Full, Half, Unknown
// True when the adapter's speed/duplex setting is fixed instead of automatic.
inline constexpr const wchar_t* kNetSpeedForced = L"net.speed_forced";
// Roll-up (Component id "devices/summary").
inline constexpr const wchar_t* kDevicesTotal = L"devices.total";                          // int
inline constexpr const wchar_t* kDevicesProblemCount = L"devices.problem_count";           // int, codes that are not info
inline constexpr const wchar_t* kDevicesSignatureCheck = L"devices.signature_check";       // text, or unavailable + reason

// --- OS integrity, security, configuration -----------------------------------------------
inline constexpr const wchar_t* kOsPendingReboot = L"os.pending_reboot";  // bool
inline constexpr const wchar_t* kOsComponentStoreCorrupt = L"os.component_store_corrupt";  // bool
inline constexpr const wchar_t* kSecDefenderRealtime = L"security.defender_realtime";  // bool
inline constexpr const wchar_t* kSecFirewallAllProfiles = L"security.firewall_all_profiles";  // bool
inline constexpr const wchar_t* kSecSecureBoot = L"security.secure_boot";  // bool
// Windows servicing and update (os_security collector).
inline constexpr const wchar_t* kOsSfcUnrepairedFiles = L"os.sfc_unrepaired_files";  // last sfc run in CBS.log
inline constexpr const wchar_t* kOsSfcRepairedFiles = L"os.sfc_repaired_files";
inline constexpr const wchar_t* kOsSfcCompleted = L"os.sfc_completed";                // bool
inline constexpr const wchar_t* kOsSfcLastRun = L"os.sfc_last_run";                    // text, local time
inline constexpr const wchar_t* kOsUpdateServiceDisabled = L"os.update_service_disabled";  // bool (wuauserv Start = 4)
inline constexpr const wchar_t* kOsDaysSinceLastUpdate = L"os.days_since_last_update";     // last successful install
inline constexpr const wchar_t* kOsActivationStatus = L"os.activation_status";             // text
inline constexpr const wchar_t* kOsActivated = L"os.activated";                            // bool
// Protection (os_security collector).
inline constexpr const wchar_t* kSecAntivirusActive = L"security.antivirus_active";  // bool, any enabled product
inline constexpr const wchar_t* kSecAntivirusUpToDate = L"security.antivirus_up_to_date";  // bool, enabled ones
inline constexpr const wchar_t* kSecThirdPartyAntivirusActive = L"security.third_party_antivirus_active";  // bool
inline constexpr const wchar_t* kSecDefenderSignatureAgeDays = L"security.defender_signature_age_days";
inline constexpr const wchar_t* kSecUacEnabled = L"security.uac_enabled";          // bool (EnableLUA)
inline constexpr const wchar_t* kSecUacPrompts = L"security.uac_prompts";          // bool (admins are asked)
inline constexpr const wchar_t* kSecSmb1Enabled = L"security.smb1_enabled";        // bool
inline constexpr const wchar_t* kSecMemoryIntegrity = L"security.memory_integrity";  // bool (HVCI running)
inline constexpr const wchar_t* kSecBitLockerSystemDrive = L"security.bitlocker_system_drive";  // text
inline constexpr const wchar_t* kPowerPlanGuid = L"power.plan_guid";       // text, lower-case GUID
inline constexpr const wchar_t* kPowerPlanName = L"power.plan_name";       // text, display only
inline constexpr const wchar_t* kPowerOnAc = L"power.on_ac";               // bool
inline constexpr const wchar_t* kBiosAgeYears = L"bios.age_years";         // number

// --- Configuration collector (Component category Configuration, ids "config/...") ---------
inline constexpr const wchar_t* kCfgStartupEnabled = L"config.startup_enabled";    // int, enabled startup programs
inline constexpr const wchar_t* kCfgStartupComplete = L"config.startup_complete";  // bool, every source was readable
inline constexpr const wchar_t* kCfgVisualEffects = L"config.visual_effects";      // text
inline constexpr const wchar_t* kCfgGameMode = L"config.game_mode";                // text
inline constexpr const wchar_t* kCfgGpuScheduling = L"config.gpu_scheduling";      // text
inline constexpr const wchar_t* kDisplayRefreshHz = L"display.refresh_hz";         // int, current mode
inline constexpr const wchar_t* kDisplayMaxRefreshHz = L"display.max_refresh_hz";  // int, best at that resolution
inline constexpr const wchar_t* kPcieLinkWidth = L"pcie.link_width";               // int, lanes (NVMe controller)
inline constexpr const wchar_t* kPcieMaxLinkWidth = L"pcie.max_link_width";        // int, lanes
inline constexpr const wchar_t* kPcieLinkGen = L"pcie.link_gen";                   // int, PCIe generation
inline constexpr const wchar_t* kPcieMaxLinkGen = L"pcie.max_link_gen";            // int, PCIe generation

// --- Opt-in active tests (component ids "active/...", see docs/ACTIVE-TESTS.md) -----------
inline constexpr const wchar_t* kActiveEnd = L"active.end";  // text: how the test ended
// CPU sustained load (component "active/cpu-load", category Processor).
inline constexpr const wchar_t* kActiveCpuUnits = L"active.cpu.units_verified";        // int
inline constexpr const wchar_t* kActiveCpuErrors = L"active.cpu.computation_errors";   // int
inline constexpr const wchar_t* kActiveCpuClockDropPct = L"active.cpu.clock_drop_pct";  // number
inline constexpr const wchar_t* kActiveCpuLimitedSharePct = L"active.cpu.limited_share_pct";  // number
inline constexpr const wchar_t* kActiveCpuLimitMinPct = L"active.cpu.limit_min_pct";  // number
inline constexpr const wchar_t* kActiveCpuStartMhz = L"active.cpu.start_mhz";          // number
inline constexpr const wchar_t* kActiveCpuSustainedMhz = L"active.cpu.sustained_mhz";  // number
inline constexpr const wchar_t* kActiveCpuMaxZoneC = L"active.cpu.max_zone_c";          // number
inline constexpr const wchar_t* kActiveCpuZoneLimitC = L"active.cpu.zone_limit_c";      // number
inline constexpr const wchar_t* kActiveCpuStoppedHot = L"active.cpu.stopped_by_temperature";  // bool
// Memory patterns (component "active/memory-patterns", category Memory).
inline constexpr const wchar_t* kActiveMemTestedMb = L"active.memory.tested_mb";      // int
inline constexpr const wchar_t* kActiveMemMismatches = L"active.memory.mismatches";   // int
// Disk read speed (component "active/disk-read", category Storage).
inline constexpr const wchar_t* kActiveDiskClass = L"active.disk.class";              // text, diskClassName
inline constexpr const wchar_t* kActiveDiskFileMb = L"active.disk.file_mb";           // int
inline constexpr const wchar_t* kActiveDiskSeqMbps = L"active.disk.seq_read_mbps";   // number

// --- Services (component ids "services/...", see docs/SERVICES.md) -----------------------
// Roll-up (Component id "services/summary"): unavailable + reason when the Service Control Manager
// or the System log could not be read.
inline constexpr const wchar_t* kSvcTotal = L"services.total";               // int, services checked
inline constexpr const wchar_t* kSvcAutomatic = L"services.automatic";       // int
inline constexpr const wchar_t* kSvcUnreadable = L"services.unreadable";     // int, configuration not readable
inline constexpr const wchar_t* kSvcEventCount = L"services.events_recent";  // int, crash + start failure events
// One component per service that needs a look. A flag is written only when true.
inline constexpr const wchar_t* kSvcAutoFailed = L"service.auto_failed";        // bool: automatic, stopped with an error
inline constexpr const wchar_t* kSvcExitCode = L"service.exit_code";            // int, Win32 exit code
inline constexpr const wchar_t* kSvcStartType = L"service.start_type";          // text
inline constexpr const wchar_t* kSvcState = L"service.state";                   // text
inline constexpr const wchar_t* kSvcCoreDisabled = L"service.core_disabled";    // bool: a core service set to Disabled
inline constexpr const wchar_t* kSvcCoreRole = L"service.core_role";            // text: what stops working
inline constexpr const wchar_t* kSvcBinaryMissing = L"service.binary_missing";  // bool: third-party executable not found
inline constexpr const wchar_t* kSvcBinary = L"service.binary";                 // text: the executable path
inline constexpr const wchar_t* kSvcCrashEvents = L"service.crash_events";      // int, 7031 + 7034 in the window
inline constexpr const wchar_t* kSvcStartFailures = L"service.start_failures";  // int, 7000 + 7009 + 7023 in the window
inline constexpr const wchar_t* kSvcEventDays = L"service.event_days";          // int, window length

// --- Network adapters ----------------------------------------------------------------------
// Roll-up (component "network/summary") and one component per physical adapter ("network/<hash>");
// a driver that logged resets but matches no adapter gets a component of its own with only the
// event facts. Link speed and duplex stay on the Devices components (net.* above).
inline constexpr const wchar_t* kNetAdapters = L"network.adapters";            // int, physical adapters read
inline constexpr const wchar_t* kNetConnectedAdapters = L"network.connected";  // int, with the link up
inline constexpr const wchar_t* kNetEventCount = L"network.events_recent";     // int, driver events in the window
inline constexpr const wchar_t* kAdapterKind = L"adapter.kind";                // text: Ethernet, Wi-Fi, Other
inline constexpr const wchar_t* kAdapterMedia = L"adapter.media";              // text: Connected, Disconnected, Unknown
inline constexpr const wchar_t* kAdapterPackets = L"adapter.packets";          // int, delivered in + requested out
inline constexpr const wchar_t* kAdapterErrors = L"adapter.errors";            // int, InErrors + OutErrors
inline constexpr const wchar_t* kAdapterDiscards = L"adapter.discards";        // int, InDiscards + OutDiscards
inline constexpr const wchar_t* kAdapterErrorPct = L"adapter.error_pct";       // double, % of offered packets; absent without traffic
inline constexpr const wchar_t* kAdapterDiscardPct = L"adapter.discard_pct";   // double, same
inline constexpr const wchar_t* kAdapterResets = L"adapter.driver_resets";     // int, resets in the window
inline constexpr const wchar_t* kAdapterLinkLost = L"adapter.link_lost";       // int, link-loss events in the window
inline constexpr const wchar_t* kAdapterEventDays = L"adapter.event_days";     // int, window length
inline constexpr const wchar_t* kAdapterDhcp = L"adapter.dhcp";                // bool, IPv4 DHCP enabled
inline constexpr const wchar_t* kAdapterDnsLocal = L"adapter.dns_local";       // int, DNS servers on the local network
inline constexpr const wchar_t* kAdapterDnsPublic = L"adapter.dns_public";     // int, other DNS servers
inline constexpr const wchar_t* kAdapterGateway = L"adapter.gateway";          // bool, a default gateway is set
inline constexpr const wchar_t* kWifiSignalQuality = L"wifi.signal_quality";   // int 0..100
inline constexpr const wchar_t* kWifiSignalDbm = L"wifi.signal_dbm";           // double, derived from the quality
inline constexpr const wchar_t* kWifiRxMbps = L"wifi.rx_mbps";                 // double, receive link rate
inline constexpr const wchar_t* kWifiTxMbps = L"wifi.tx_mbps";                 // double, transmit link rate

}  // namespace fact

enum class FactState { Missing, Unavailable, Present };

template <class T>
struct Fact {
    FactState state = FactState::Missing;
    T value{};
    std::wstring reason;                // Set when Unavailable.
    const Property* property = nullptr;  // The source property, for evidence.

    bool present() const { return state == FactState::Present; }
    bool unavailable() const { return state == FactState::Unavailable; }
};

// Typed, read-only access to one component's properties.
class Facts {
public:
    explicit Facts(const Component& component) : component_(component) {}

    const Component& component() const { return component_; }

    Fact<double> number(std::wstring_view key) const;  // Accepts integer and floating point values.
    Fact<bool> flag(std::wstring_view key) const;
    Fact<std::wstring> text(std::wstring_view key) const;

private:
    const Property* find(std::wstring_view key) const;
    const Component& component_;
};

// "key = value unit", attributed to the interface the collector named.
Evidence evidenceOf(const Property& property);

}  // namespace pchc::rules
