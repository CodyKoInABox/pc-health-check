#include "core/rules/storage.h"

#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

constexpr auto S = Category::Storage;

constexpr RuleInfo kRules[] = {
    {L"storage.smart.overall", S, L"Drive SMART self-assessment", L"smart.overall_passed",
     L"Failed = confirmed problem", L"The drive's own overall-health verdict (ATA SMART / NVMe)"},
    {L"storage.nvme.critical-warning", S, L"NVMe critical warning flags", L"nvme.critical_warning",
     L"Any of bits 0-5 set = confirmed problem", L"NVMe base spec, SMART / Health log (02h), Critical Warning"},
    {L"storage.nvme.percentage-used", S, L"NVMe endurance used", L"nvme.percentage_used",
     L">= 80 % possible, >= 100 % confirmed (rated endurance consumed)",
     L"NVMe base spec, Percentage Used; 80 % is a heuristic early warning"},
    {L"storage.nvme.available-spare", S, L"NVMe spare capacity",
     L"nvme.available_spare_pct, nvme.available_spare_threshold_pct",
     L"Spare at or below the drive's threshold = confirmed problem",
     L"NVMe base spec, Available Spare / Available Spare Threshold"},
    {L"storage.nvme.media-errors", S, L"NVMe media and data integrity errors", L"nvme.media_errors",
     L"> 0 = possible problem", L"NVMe base spec, Media and Data Integrity Errors counter"},
    {L"storage.ata.reallocated-sectors", S, L"Reallocated sectors", L"ata.reallocated_sectors",
     L"> 0 = possible problem", L"ATA SMART attribute 5; Backblaze drive statistics (heuristic)"},
    {L"storage.ata.reported-uncorrectable", S, L"Reported uncorrectable errors", L"ata.reported_uncorrectable",
     L"> 0 = possible problem", L"ATA SMART attribute 187; Backblaze drive statistics (heuristic)"},
    {L"storage.ata.pending-sectors", S, L"Pending (unstable) sectors", L"ata.pending_sectors",
     L"> 0 = possible problem", L"ATA SMART attribute 197; Backblaze drive statistics (heuristic)"},
    {L"storage.ata.offline-uncorrectable", S, L"Offline uncorrectable sectors", L"ata.offline_uncorrectable",
     L"> 0 = possible problem", L"ATA SMART attribute 198; Backblaze drive statistics (heuristic)"},
    {L"storage.ata.crc-errors", S, L"Interface CRC errors", L"ata.crc_errors",
     L"> 0 = possible problem (cable or connector, not the media)", L"ATA SMART attribute 199 (heuristic)"},
    {L"storage.ata.failing-attributes", S, L"SMART attributes beyond their threshold", L"ata.failing_attributes",
     L"Any attribute at or below its own threshold = confirmed problem",
     L"ATA SMART: normalized value vs. the drive's threshold"},
    {L"storage.ata.ssd-life", S, L"SATA SSD life remaining", L"ata.ssd_life_remaining_pct",
     L"<= 20 % left possible, <= 1 % confirmed (rated endurance consumed)",
     L"Vendor wear attribute (Samsung 177, Intel 233, Crucial/Micron 202, Kingston 231); same early warning as NVMe"},
    {L"storage.temperature", S, L"Drive temperature",
     L"disk.temperature_c, disk.media_type, nvme.warning_temp_c, nvme.critical_temp_c",
     L">= drive critical temp = confirmed; >= drive warning temp (or 60 C HDD / 70 C SSD) = possible",
     L"NVMe Identify (WCTEMP/CCTEMP); vendor data sheets for the fallback limits"},
    {L"storage.health-data", S, L"Drive health data", L"disk.health_data",
     L"No health data readable for a drive = could not verify (never a problem by itself)",
     L"ATA SMART / NVMe health log access, as reported by the storage collector"},
    {L"storage.volume.free-space", S, L"Free space on a volume", L"volume.free_pct, volume.free_bytes",
     L"< 10 % free = possible; < 1 GiB free = confirmed", L"Heuristic"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

constexpr TagSet kWear{Tag::Wear};
constexpr TagSet kMaintenance{Tag::Maintenance};

bool isNvme(const Facts& f) {
    const Fact<std::wstring> t = f.text(fact::kDiskMediaType);
    return t.present() && t.value == L"NVMe";
}

template <class T>
bool handleUnavailable(const Fact<T>& fact, std::wstring_view ruleId, const Component& c, const wchar_t* what,
                       std::vector<Finding>& out) {
    return noteUnavailable(fact, rule(ruleId), c, what, out);
}

void healthData(const Component& c, const Facts& f, std::vector<Finding>& out) {
    noteUnavailable(f.text(fact::kDiskHealthData), rule(L"storage.health-data"), c, L"Drive health (SMART)", out);
}

void smartOverall(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto passed = f.flag(fact::kSmartOverallPassed);
    if (handleUnavailable(passed, L"storage.smart.overall", c, L"Drive health self-assessment", out)) return;
    if (!passed.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({passed.property});
    if (passed.value) {
        p.status = Status::Ok;
        p.title = L"The drive reports itself healthy";
        p.explanation = L"The drive's own SMART self-assessment says it is healthy. This is the drive's opinion; "
                        L"the other checks below look at the details behind it.";
    } else {
        p.status = Status::Confirmed;
        p.title = L"The drive reports that it is failing";
        p.explanation = L"The drive's own SMART self-assessment reports a failure. Drives set this only when "
                        L"one of their health attributes has crossed the manufacturer's limit.";
        p.recommendation = L"Back up your data now and plan to replace this drive.";
    }
    out.push_back(makeFinding(rule(L"storage.smart.overall"), c, std::move(p)));
}

void nvmeCriticalWarning(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto w = f.number(fact::kNvmeCriticalWarning);
    if (handleUnavailable(w, L"storage.nvme.critical-warning", c, L"NVMe critical warning flags", out)) return;
    if (!w.present()) return;
    static constexpr struct {
        unsigned bit;
        const wchar_t* text;
    } kBits[] = {{0, L"available spare capacity is below the threshold"},
                 {1, L"temperature is outside its allowed range"},
                 {2, L"reliability is degraded (media or internal errors)"},
                 {3, L"the drive has switched to read-only mode"},
                 {4, L"the volatile memory backup has failed"},
                 {5, L"the persistent memory region is read-only"}};
    const auto bits = static_cast<std::uint32_t>(w.value) & threshold::kNvmeCriticalWarningMask;
    FindingParts p;
    p.evidence = evidenceFrom({w.property});
    if (bits == 0) {
        p.status = Status::Ok;
        p.title = L"No NVMe critical warning flags are set";
        p.explanation = L"The drive's critical warning field is clear.";
    } else {
        std::wstring list;
        for (const auto& b : kBits) {
            if (!(bits & (1u << b.bit))) continue;
            if (!list.empty()) list += L"; ";
            list += b.text;
        }
        p.status = Status::Confirmed;
        p.title = L"The drive raised a critical warning";
        p.explanation = L"The drive reports that: " + list + L". The drive sets these flags itself.";
        p.recommendation = L"Back up your data now and check the drive with the manufacturer's tool; "
                           L"replace it if the warning persists.";
    }
    out.push_back(makeFinding(rule(L"storage.nvme.critical-warning"), c, std::move(p)));
}

void nvmePercentageUsed(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto used = f.number(fact::kNvmePercentageUsed);
    if (handleUnavailable(used, L"storage.nvme.percentage-used", c, L"SSD wear (endurance used)", out)) return;
    if (!used.present()) return;
    FindingParts p;
    p.tags = kWear;
    p.evidence = evidenceFrom({used.property});
    const std::wstring v = num(used.value) + L" %";
    if (used.value >= threshold::kNvmePercentageUsedExhausted) {
        p.status = Status::Confirmed;
        p.title = L"The SSD has used up its rated endurance (" + v + L")";
        p.explanation = L"The drive estimates that it has used its manufacturer-rated write endurance. It may keep "
                        L"working for a while, but it is outside the range the manufacturer guarantees.";
        p.recommendation = L"Back up your data and replace the SSD soon.";
    } else if (used.value >= threshold::kNvmePercentageUsedWarn) {
        p.status = Status::Possible;
        p.title = L"The SSD is approaching its rated endurance (" + v + L" used)";
        p.explanation = L"The drive estimates how much of its rated write endurance is consumed. It is not failing "
                        L"yet, but the end of its rated life is in sight.";
        p.recommendation = L"Keep backups current and budget for a replacement.";
    } else {
        p.status = Status::Ok;
        p.title = L"SSD wear is low (" + v + L" of rated endurance used)";
        p.explanation = L"The drive estimates that most of its rated write endurance is still available.";
    }
    out.push_back(makeFinding(rule(L"storage.nvme.percentage-used"), c, std::move(p)));
}

void nvmeSpare(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto spare = f.number(fact::kNvmeAvailableSparePct);
    const auto limit = f.number(fact::kNvmeSpareThresholdPct);
    if (handleUnavailable(spare, L"storage.nvme.available-spare", c, L"SSD spare capacity", out)) return;
    if (handleUnavailable(limit, L"storage.nvme.available-spare", c, L"SSD spare capacity", out)) return;
    if (!spare.present() || !limit.present()) return;
    FindingParts p;
    p.tags = kWear;
    p.evidence = evidenceFrom({spare.property, limit.property});
    if (spare.value <= limit.value) {
        p.status = Status::Confirmed;
        p.title = L"The SSD's spare capacity is at or below its limit (" + num(spare.value) + L" %)";
        p.explanation = L"The drive keeps spare blocks to replace worn ones. Its spare capacity has dropped to the "
                        L"manufacturer's threshold of " + num(limit.value) + L" %, which the drive treats as a warning.";
        p.recommendation = L"Back up your data now and replace the SSD.";
    } else {
        p.status = Status::Ok;
        p.title = L"The SSD has spare capacity left (" + num(spare.value) + L" %)";
        p.explanation = L"The drive's spare blocks are above its warning threshold of " + num(limit.value) + L" %.";
    }
    out.push_back(makeFinding(rule(L"storage.nvme.available-spare"), c, std::move(p)));
}

void nvmeMediaErrors(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto n = f.number(fact::kNvmeMediaErrors);
    if (handleUnavailable(n, L"storage.nvme.media-errors", c, L"NVMe media errors", out)) return;
    if (!n.present()) return;
    FindingParts p;
    p.tags = kWear;
    p.evidence = evidenceFrom({n.property});
    if (n.value > 0) {
        p.status = Status::Possible;
        p.title = num(n.value) + L" media or data integrity error(s) recorded by the drive";
        p.explanation = L"The drive counted times when it could not read back data correctly. The counter is "
                        L"cumulative over the drive's life, so older errors may be included.";
        p.recommendation = L"Back up important data and watch whether the count keeps rising between check-ups.";
    } else {
        p.status = Status::Ok;
        p.title = L"No media or data integrity errors recorded";
        p.explanation = L"The drive's error counter is zero.";
    }
    out.push_back(makeFinding(rule(L"storage.nvme.media-errors"), c, std::move(p)));
}

struct AtaCounter {
    std::wstring_view ruleId;
    const wchar_t* key;
    const wchar_t* what;      // "reallocated sectors"
    const wchar_t* meaning;   // plain-language explanation when non-zero
    const wchar_t* advice;
    TagSet tags;
    double possibleAt;
};

void ataCounter(const AtaCounter& a, const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto n = f.number(a.key);
    const std::wstring what = a.what;
    if (handleUnavailable(n, a.ruleId, c, a.what, out)) return;
    if (!n.present()) return;
    FindingParts p;
    p.tags = a.tags;
    p.evidence = evidenceFrom({n.property});
    if (n.value >= a.possibleAt) {
        p.status = Status::Possible;
        p.title = num(n.value) + L" " + what;
        p.explanation = a.meaning;
        p.recommendation = a.advice;
    } else {
        p.status = Status::Ok;
        p.title = L"No " + what;
        p.explanation = L"The drive's counter for this is zero.";
    }
    out.push_back(makeFinding(rule(a.ruleId), c, std::move(p)));
}

void ataFailing(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto names = f.text(fact::kAtaFailingAttributes);
    if (handleUnavailable(names, L"storage.ata.failing-attributes", c, L"SMART attribute thresholds", out)) return;
    if (!names.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({names.property});
    if (names.value.empty()) {
        p.status = Status::Ok;
        p.title = L"No SMART attribute is beyond its threshold";
        p.explanation = L"Every SMART attribute is above the limit the manufacturer set for it.";
    } else {
        p.status = Status::Confirmed;
        p.title = L"SMART attribute(s) beyond their threshold: " + names.value;
        p.explanation = L"The drive's normalized value for these attributes has reached the manufacturer's failure "
                        L"threshold. This is the condition SMART exists to report.";
        p.recommendation = L"Back up your data now and replace this drive.";
    }
    out.push_back(makeFinding(rule(L"storage.ata.failing-attributes"), c, std::move(p)));
}

void ataSsdLife(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto left = f.number(fact::kAtaSsdLifeRemainingPct);
    if (handleUnavailable(left, L"storage.ata.ssd-life", c, L"SSD wear (life remaining)", out)) return;
    if (!left.present()) return;
    FindingParts p;
    p.tags = kWear;
    p.evidence = evidenceFrom({left.property});
    const std::wstring v = num(left.value) + L" %";
    if (left.value <= threshold::kAtaSsdLifeRemainingExhaustedPct) {
        p.status = Status::Confirmed;
        p.title = L"The SSD has used up its rated endurance (" + v + L" life left)";
        p.explanation = L"The drive's wear indicator has reached its end. It may keep working for a while, but it is "
                        L"outside the range the manufacturer guarantees.";
        p.recommendation = L"Back up your data and replace the SSD soon.";
    } else if (left.value <= threshold::kAtaSsdLifeRemainingWarnPct) {
        p.status = Status::Possible;
        p.title = L"The SSD is approaching its rated endurance (" + v + L" life left)";
        p.explanation = L"The drive's wear indicator shows that most of its rated write endurance is used. It is not "
                        L"failing yet, but the end of its rated life is in sight.";
        p.recommendation = L"Keep backups current and budget for a replacement.";
    } else {
        p.status = Status::Ok;
        p.title = L"SSD wear is low (" + v + L" life left)";
        p.explanation = L"The drive's wear indicator shows most of its rated write endurance is still available.";
    }
    out.push_back(makeFinding(rule(L"storage.ata.ssd-life"), c, std::move(p)));
}

void temperature(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto temp = f.number(fact::kDiskTemperatureC);
    if (handleUnavailable(temp, L"storage.temperature", c, L"Drive temperature", out)) return;
    if (!temp.present()) return;
    const auto warn = f.number(fact::kNvmeWarningTempC);
    const auto crit = f.number(fact::kNvmeCriticalTempC);
    const auto media = f.text(fact::kDiskMediaType);

    // The drive's own limits win; otherwise use the vendor data-sheet typical limit by media type.
    std::optional<double> warnAt, critAt;
    if (warn.present() && warn.value > 0) warnAt = warn.value;
    if (crit.present() && crit.value > 0) critAt = crit.value;
    if (!warnAt && media.present())
        warnAt = media.value == L"HDD" ? threshold::kHddTemperatureWarnC : threshold::kSsdTemperatureWarnC;

    FindingParts p;
    p.evidence = evidenceFrom({temp.property, warn.property, crit.property, media.property});
    const std::wstring v = num(temp.value) + L" \u00B0C";
    if (critAt && temp.value >= *critAt) {
        p.status = Status::Confirmed;
        p.title = L"The drive is at its critical temperature (" + v + L")";
        p.explanation = L"The temperature has reached the limit the drive itself reports as critical. Drives "
                        L"throttle or shut down at this point to avoid damage.";
        p.recommendation = L"Improve airflow around the drive and check that fans work; avoid heavy use until it cools.";
    } else if (warnAt && temp.value >= *warnAt) {
        p.status = Status::Possible;
        p.title = L"The drive is running hot (" + v + L")";
        p.explanation = L"This is at or above " + num(*warnAt) + L" \u00B0C, the warning level for this kind of drive. "
                        L"Sustained heat shortens drive life and can make SSDs slow down.";
        p.recommendation = L"Check case airflow and dust; consider a heatsink for an M.2 SSD.";
    } else if (warnAt) {
        p.status = Status::Ok;
        p.title = L"Drive temperature is normal (" + v + L")";
        p.explanation = L"This is below the " + num(*warnAt) + L" \u00B0C warning level. It is a single reading, "
                        L"taken when the check ran.";
    } else {
        p.status = Status::Info;
        p.title = L"Drive temperature is " + v;
        p.explanation = L"No warning limit is known for this drive, so the reading is shown without a verdict.";
    }
    out.push_back(makeFinding(rule(L"storage.temperature"), c, std::move(p)));
}

void volumeSpace(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto pct = f.number(fact::kVolumeFreePct);
    const auto bytes = f.number(fact::kVolumeFreeBytes);
    if (handleUnavailable(pct, L"storage.volume.free-space", c, L"Free space", out)) return;
    if (!pct.present()) return;
    FindingParts p;
    p.tags = kMaintenance;
    p.evidence = evidenceFrom({pct.property, bytes.property});
    const std::wstring v = num(pct.value) + L" % free";
    const bool low = (bytes.present() && bytes.value < threshold::kVolumeFreeBytesConfirmed) ||
                     pct.value < threshold::kVolumeFreePctPossible;
    if (low) p.tags.add(Tag::Bottleneck);  // A full drive slows Windows down and blocks updates.
    if (bytes.present() && bytes.value < threshold::kVolumeFreeBytesConfirmed) {
        p.status = Status::Confirmed;
        p.title = L"Almost no free space (" + v + L")";
        p.explanation = L"Less than 1 GiB is free. Windows needs room for updates, temporary files and the page file, "
                        L"so things will start failing.";
        p.recommendation = L"Free up space now: empty the Recycle Bin, run Disk Cleanup and uninstall unused programs.";
    } else if (pct.value < threshold::kVolumeFreePctPossible) {
        p.status = Status::Possible;
        p.title = L"Low free space (" + v + L")";
        p.explanation = L"Below 10 % free, drives slow down and Windows Update can fail for lack of room.";
        p.recommendation = L"Free up space or move large files to another drive.";
    } else {
        p.status = Status::Ok;
        p.title = L"Enough free space (" + v + L")";
        p.explanation = L"The volume has comfortable headroom.";
    }
    out.push_back(makeFinding(rule(L"storage.volume.free-space"), c, std::move(p)));
}

}  // namespace

std::span<const RuleInfo> storageRules() { return kRules; }

void evaluateStorage(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        if (c.category != Category::Storage) continue;
        const Facts f(c);
        healthData(c, f, out);
        smartOverall(c, f, out);
        if (isNvme(f) || f.number(fact::kNvmeCriticalWarning).state != FactState::Missing) {
            nvmeCriticalWarning(c, f, out);
            nvmePercentageUsed(c, f, out);
            nvmeSpare(c, f, out);
            nvmeMediaErrors(c, f, out);
        }
        ataCounter({L"storage.ata.reallocated-sectors", fact::kAtaReallocatedSectors, L"reallocated sector(s)",
                    L"The drive found damaged areas and moved their data to spare sectors. A few can be harmless, but "
                    L"drives with reallocated sectors fail more often than drives with none.",
                    L"Back up important data and check whether the count rises between check-ups.", kWear,
                    threshold::kAtaCounterPossible},
                   c, f, out);
        ataCounter({L"storage.ata.reported-uncorrectable", fact::kAtaReportedUncorrectable,
                    L"uncorrectable read error(s) reported",
                    L"The drive reported reads that its error correction could not fix.",
                    L"Back up important data and check whether the count rises between check-ups.", kWear,
                    threshold::kAtaCounterPossible},
                   c, f, out);
        ataCounter({L"storage.ata.pending-sectors", fact::kAtaPendingSectors, L"pending sector(s) waiting for reallocation",
                    L"The drive has sectors it could not read and is waiting to rewrite or replace them. Unlike "
                    L"reallocated sectors, the data in these may already be lost.",
                    L"Back up important data now; a full-surface check by the manufacturer's tool can show more.", kWear,
                    threshold::kAtaCounterPossible},
                   c, f, out);
        ataCounter({L"storage.ata.offline-uncorrectable", fact::kAtaOfflineUncorrectable,
                    L"offline uncorrectable sector(s)",
                    L"The drive's background scan found sectors it cannot read back correctly.",
                    L"Back up important data now and consider replacing the drive.", kWear,
                    threshold::kAtaCounterPossible},
                   c, f, out);
        ataCounter({L"storage.ata.crc-errors", fact::kAtaCrcErrors, L"interface CRC error(s)",
                    L"Data was corrupted on its way between the drive and the computer and had to be resent. This "
                    L"usually points to a loose or faulty cable or connector, not the drive's media.",
                    L"Reseat or replace the SATA cable and check the connector.", kMaintenance,
                    threshold::kAtaCrcErrorsPossible},
                   c, f, out);
        ataFailing(c, f, out);
        ataSsdLife(c, f, out);
        temperature(c, f, out);
        volumeSpace(c, f, out);
    }
}

}  // namespace pchc::rules
