// Every threshold the rules use, in one place, each with where it comes from.
//
// Three kinds exist and are labelled as such:
//   [spec]      defined by a standard or by the drive itself (NVMe / SMART / SMBIOS).
//   [vendor]    typical vendor data-sheet limits.
//   [heuristic] engineering rules of thumb where no authoritative limit exists. These are
//               deliberately conservative, only ever produce "possible" (never "confirmed")
//               on their own, and are listed in docs/RULES.md so users can judge them.
#pragma once

#include <cstdint>

namespace pchc::rules::threshold {

// --- NVMe (NVM Express Base Specification, Get Log Page 02h "SMART / Health Information") ---
// Critical Warning bits (byte 0): 0 spare below threshold, 1 temperature, 2 reliability
// degraded, 3 media read-only, 4 volatile memory backup failed, 5 persistent memory region
// read-only. [spec] Any set bit is the drive reporting a problem.
inline constexpr std::uint32_t kNvmeCriticalWarningMask = 0x3F;

// "Percentage Used" is the vendor's estimate of endurance consumed; 100 means the rated
// endurance is used up (the value may keep rising to 255 and the drive may keep working).
// [spec] 100 = rated endurance consumed.
inline constexpr double kNvmePercentageUsedExhausted = 100.0;
// [heuristic] Flag 'approaching end of rated life' at 80 %, so there is time to plan a replacement.
inline constexpr double kNvmePercentageUsedWarn = 80.0;

// SATA SSD wear attributes count down from 100 (life remaining); the same early warning as
// NVMe applies at 100 - 80 = 20 % left. [vendor] Intel documents 233 bottoming out at 1 when
// the rated endurance is reached; Samsung, Crucial/Micron and Kingston behave the same way.
inline constexpr double kAtaSsdLifeRemainingWarnPct = 100.0 - kNvmePercentageUsedWarn;
inline constexpr double kAtaSsdLifeRemainingExhaustedPct = 1.0;

// "Available Spare" at or below "Available Spare Threshold" raises Critical Warning bit 0.
// [spec] Same comparison the drive makes itself.

// --- ATA SMART counters (raw values) ---------------------------------------------------
// Backblaze's multi-year drive statistics ("Hard Drive SMART Stats") found drives with a
// non-zero raw value for attributes 5, 187, 188, 197 and 198 fail far more often than drives
// with zeros. [heuristic] Any non-zero raw value is a 'possible problem'.
inline constexpr double kAtaCounterPossible = 1.0;
// Attribute 199 (UDMA CRC errors) counts transfer errors on the cable/connector, not media
// damage. [heuristic] Non-zero means check the cable; it never indicates a failing drive alone.
inline constexpr double kAtaCrcErrorsPossible = 1.0;

// --- Temperature (storage) --------------------------------------------------------------
// When the drive publishes its own warning/critical composite temperatures (NVMe Identify
// Controller WCTEMP/CCTEMP) those are used. Otherwise:
// [vendor] 3.5" and 2.5" hard drive data sheets (WD, Seagate) specify about 60 C maximum
// operating temperature; consumer SSD data sheets typically specify 70 C.
inline constexpr double kHddTemperatureWarnC = 60.0;
inline constexpr double kSsdTemperatureWarnC = 70.0;

// --- Drivers --------------------------------------------------------------------------------
// [heuristic] A vendor driver for a network, storage, USB or chipset device that is older than
// this is worth a look: vendors ship fixes for stability, security and compatibility. Old is
// not broken: a driver can be old because the vendor has not published a newer one.
inline constexpr double kDriverAgeDaysPossible = 5.0 * 365.25;

// --- Volumes ------------------------------------------------------------------------------
// [heuristic] Below 10 % free, NTFS fragmentation, SSD write amplification and Windows
// Update servicing all degrade; below 1 GiB free Windows cannot reliably create restore
// points, page file growth or temp files.
inline constexpr double kVolumeFreePctPossible = 10.0;
inline constexpr double kVolumeFreeBytesConfirmed = 1.0 * 1024 * 1024 * 1024;

// --- Memory --------------------------------------------------------------------------------
// [heuristic] Commit charge above 90 % of the commit limit means allocations will start
// failing soon; Windows warns the user near this level as well.
inline constexpr double kCommitPctPossible = 90.0;
// [heuristic] A fixed-size page file whose maximum is below this fraction of RAM leaves the
// commit limit close to RAM and is likely too small for a kernel crash dump.
inline constexpr double kPageFileRamFractionPossible = 0.125;

// --- Graphics ------------------------------------------------------------------------------
// GPU temperature is judged only against the limits the GPU reports (NVML slowdown /
// shutdown / max operating thresholds) [vendor]; there is no built-in number.
// [heuristic] A graphics driver package older than 2 years is worth updating.
inline constexpr double kGpuDriverAgeDaysPossible = 730.0;

// --- Stability events (counts inside the scanned window) ---------------------------------
// [heuristic] One blue screen or unexpected shutdown is a 'possible problem' (power loss and
// holding the power button also log it); repeated ones are a confirmed pattern.
inline constexpr double kRepeatedCrashCount = 3.0;

// [heuristic] Corrected hardware errors were fixed by the hardware; a few are normal (some
// platforms log them routinely), a steady stream in 30 days is worth a look.
inline constexpr double kFrequentCorrectedHardwareErrors = 10.0;

// --- Battery -------------------------------------------------------------------------------
// Wear = 1 - full charge capacity / design capacity, both reported by the battery.
// [vendor] Apple and Dell/HP service guidance treat 80 % remaining capacity as the point of
// noticeable wear. Shown as information from 20 % wear; flagged from 40 %; confirmed from 60 %.
inline constexpr double kBatteryWearInfoPct = 20.0;
inline constexpr double kBatteryWearPossiblePct = 40.0;
inline constexpr double kBatteryWearConfirmedPct = 60.0;
// Charge cycles. [heuristic] Vendors rate laptop batteries for roughly 300 to 1000 full charge
// cycles before capacity falls to about 80 % (Apple documents 1000 for current MacBooks; many
// Windows laptop makers rate 300 to 500). Shown as information from 500 and flagged from 1000.
inline constexpr double kBatteryCyclesInfo = 500.0;
inline constexpr double kBatteryCyclesPossible = 1000.0;

// --- OS integrity and security --------------------------------------------------------------
// [heuristic] Windows quality updates ship monthly; no successful install for two months
// means at least one monthly update was missed.
inline constexpr double kDaysWithoutUpdatesPossible = 60.0;
// [heuristic] Defender normally updates its signatures several times a day; a week old
// means updates are not reaching it.
inline constexpr double kDefenderSignatureAgeDaysPossible = 7.0;

// --- Configuration ---------------------------------------------------------------------------
// [heuristic] Firmware older than this deserves a look at the vendor's support page.
inline constexpr double kBiosAgeYearsInfo = 5.0;
// [heuristic] Firmware this old has missed years of microcode and security fixes
// (for example the 2018 Spectre/Meltdown updates for a 2016 board).
inline constexpr double kBiosAgeYearsPossible = 10.0;
// [heuristic] Typical PCs start 5 to 15 programs at sign-in; this many slows sign-in noticeably.
inline constexpr double kStartupProgramsPossible = 25.0;
// A display running this many Hz below the best mode at the same resolution is not using its
// refresh rate. The gap ignores 59 vs 60 Hz (the 59.94 Hz television timing).
inline constexpr double kRefreshGapHzPossible = 2.0;

}  // namespace pchc::rules::threshold
