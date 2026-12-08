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

// --- Opt-in active tests (docs/ACTIVE-TESTS.md) -------------------------------------------
// CPU load. "% Performance Limit" below 100 means Windows or the platform caps performance
// (Microsoft counter definition: power policy, power budget, overheating or other hardware
// limits). [heuristic] The load counts as limited when that holds in at least half of the
// samples (the same rule as the passive check), and as slowed down when the sustained clock is
// at least 10 % below the clock at the start of the load. Both only ever give "possible".
inline constexpr double kActiveCpuUnlimitedPct = 100.0;
inline constexpr double kActiveCpuLimitedSharePct = 50.0;
inline constexpr double kActiveCpuClockDropPct = 10.0;
// Temperature guard. [spec] ACPI _CRT is the critical trip point at which the OS must shut the
// machine down; the load stops 5 degrees C before the lowest one reported. Trip points outside
// 40..130 degrees C are ignored as implausible. [heuristic] 90 degrees C when no trip point is known.
inline constexpr double kActiveZoneTripMarginC = 5.0;
inline constexpr double kActiveZoneTripPlausibleMinC = 40.0;
inline constexpr double kActiveZoneTripPlausibleMaxC = 130.0;
inline constexpr double kActiveZoneDefaultLimitC = 90.0;
// Disk sequential read (1 MiB blocks, 4 in flight, no Windows cache). Ballparks:
//   HDD: [vendor] data sheets list about 100 to 250 MB/s sustained for 5400 to 7200 rpm drives.
//   SATA SSD: [spec] SATA 6 Gb/s carries at most about 600 MB/s after 8b/10b coding; [vendor]
//     data sheets list 500 to 560 MB/s.
//   NVMe: [spec] PCIe 3.0 x4 carries about 3.9 GB/s, PCIe 4.0 x4 about 7.9 GB/s; [vendor] drives
//     list 1,500 to 7,400 MB/s. The link generation is not known here, so one NVMe class.
// [heuristic] "Far below its class" = under about a third of the low end of the typical range.
// Only ever "possible": a busy disk, an antivirus scan or power saving can explain it.
inline constexpr double kDiskHddTypicalLowMBps = 100.0, kDiskHddTypicalHighMBps = 250.0, kDiskHddFloorMBps = 35.0;
inline constexpr double kDiskSataSsdTypicalLowMBps = 500.0, kDiskSataSsdTypicalHighMBps = 560.0, kDiskSataSsdFloorMBps = 150.0;
inline constexpr double kDiskNvmeTypicalLowMBps = 1500.0, kDiskNvmeTypicalHighMBps = 7400.0, kDiskNvmeFloorMBps = 500.0;
// [heuristic] Files smaller than this are too short a run to judge.
inline constexpr double kDiskJudgeMinFileMB = 256.0;

// --- Services ---------------------------------------------------------------------------
// [heuristic] One crash or failed start can be a bad shutdown or a transient dependency; the same
// service failing this many times in the 30-day window is a pattern. Fewer is information.
inline constexpr int kServiceEventsRepeated = 3;
// A service with fewer events than this is counted in the roll-up but not listed on its own.
inline constexpr int kServiceEventsListed = 2;

// --- Network adapters -------------------------------------------------------------------
// [spec + heuristic] IEEE 802.3 clause 40.1.1 sets the 1000BASE-T objective at a bit error ratio of
// 1e-10, which is roughly one bad 1,500-byte frame in 800,000. A healthy link is far below 0.1% of
// packets in error; a bad cable, port or connector shows up in the percents. The packet floor keeps
// a handful of errors on a lightly used adapter from being judged.
inline constexpr double kAdapterErrorMinCount = 100;
inline constexpr double kAdapterErrorPct = 0.1;
// [heuristic] Discards are packets the driver or stack dropped while healthy (unwanted multicast,
// a protocol not bound, a burst larger than the receive buffer), so only an extreme share counts.
inline constexpr double kAdapterDiscardMinCount = 1000;
inline constexpr double kAdapterDiscardPct = 5.0;
// [heuristic] Same pattern rule as services: a reset can follow a driver update, sleep or a cable
// pulled; the same adapter resetting this many times in the 30-day window is a pattern.
inline constexpr int kAdapterResetsRepeated = 3;

}  // namespace pchc::rules::threshold
