#include "core/rules/stability.h"

#include "core/rules/thresholds.h"

namespace pchc::rules {
namespace {

constexpr Category St = Category::Stability;

constexpr RuleInfo kRules[] = {
    {L"stability.whea", St, L"Uncorrected hardware errors reported by Windows (WHEA)", L"events.whea_hardware_errors",
     L"> 0 = confirmed problem", L"Microsoft-Windows-WHEA-Logger events at Error or Critical level"},
    {L"stability.whea-corrected", St, L"Corrected hardware errors reported by Windows (WHEA)",
     L"events.whea_corrected_errors", L">= 1 info, >= 10 possible",
     L"Microsoft-Windows-WHEA-Logger events at Warning level; count threshold is a heuristic"},
    {L"stability.bugchecks", St, L"Blue screens (bug checks)", L"events.bugchecks",
     L">= 1 possible, >= 3 confirmed", L"BugCheck 1001 / Kernel-Power 41 with a stop code, one per restart; count threshold is a heuristic"},
    {L"stability.unexpected-shutdowns", St, L"Unexpected shutdowns", L"events.unexpected_shutdowns",
     L">= 1 possible, >= 3 confirmed", L"Kernel-Power 41 / EventLog 6008; count threshold is a heuristic"},
    {L"stability.disk-errors", St, L"Disk errors in the event log", L"events.disk_errors", L"> 0 = possible",
     L"Storage driver events 7, 11, 51, 129, 153 (docs/STABILITY.md)"},
    {L"stability.filesystem-corruption", St, L"File system corruption reports", L"events.filesystem_corruption",
     L"> 0 = confirmed problem", L"NTFS events 55 and 98"},
    {L"stability.gpu-resets", St, L"Graphics driver resets", L"events.gpu_driver_resets",
     L">= 1 possible, >= 3 confirmed", L"Display event 4101 (TDR); count threshold is a heuristic"},
    {L"stability.app-crashes", St, L"Application crashes", L"events.app_crashes", L">= 1 info",
     L"Application Error event 1000"},
    {L"stability.app-hangs", St, L"Applications that stopped responding", L"events.app_hangs", L">= 1 info",
     L"Application Hang event 1002"},
    {L"stability.reliability-index", St, L"Reliability Monitor stability index", L"events.reliability_index",
     L"Shown for information only", L"Win32_ReliabilityStabilityMetrics (Windows' own 1-10 score)"},
    {L"stability.correlation.disk-errors-and-drive-damage", St, L"Disk errors that match drive-reported damage",
     L"events.disk_errors + storage findings tagged wear at possible or worse",
     L"Both present = confirmed problem", L"Two independent sources agreeing"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

std::wstring windowText(const Facts& f) {
    const auto days = f.number(fact::kEventsWindowDays);
    return days.present() ? L"in the last " + num(days.value) + L" days" : std::wstring(L"in the scanned period");
}

// Properties "<key>.<anything>" (90-day count, first/last seen, recent records) that the
// collector attaches to a count, shown as evidence so each number can be traced to events.
void appendDetailEvidence(const Component& c, std::wstring_view key, std::vector<Evidence>& out) {
    for (const Property& p : c.properties) {
        if (p.key.size() <= key.size() + 1 || p.key.compare(0, key.size(), key) != 0 || p.key[key.size()] != L'.')
            continue;
        if (const auto* text = std::get_if<std::wstring>(&p.value)) out.push_back({p.source, *text});
        else if (isAvailable(p.value)) out.push_back({p.source, p.key + L" = " + formatValue(p.value)});
    }
}

struct CountRule {
    std::wstring_view id;
    const wchar_t* key;
    const wchar_t* what;      // Plural noun phrase: "blue screens".
    const wchar_t* meaning;
    const wchar_t* advice;
    double possibleAt;        // Count at which the status becomes Possible.
    double confirmedAt;       // Count at which it becomes Confirmed.
    double noticeAt = 1e300;  // Count at which a below-Possible count is reported as Info.
};

void countRule(const CountRule& r, const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto n = f.number(r.key);
    if (noteUnavailable(n, rule(r.id), c, r.what, out) || !n.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({n.property, f.number(fact::kEventsWindowDays).property});
    appendDetailEvidence(c, r.key, p.evidence);
    const std::wstring when = windowText(f);
    if (n.value >= r.confirmedAt) {
        p.status = Status::Confirmed;
    } else if (n.value >= r.possibleAt) {
        p.status = Status::Possible;
    } else if (n.value >= r.noticeAt) {
        p.status = Status::Info;
    } else {
        p.status = Status::Ok;
        p.title = L"No " + std::wstring(r.what) + L" " + when;
        p.explanation = L"The event log shows none in the scanned period. Older history may have been cleared or rotated out.";
        out.push_back(makeFinding(rule(r.id), c, std::move(p)));
        return;
    }
    p.title = num(n.value) + L" " + r.what + L" " + when;
    p.explanation = r.meaning;
    p.recommendation = r.advice;
    out.push_back(makeFinding(rule(r.id), c, std::move(p)));
}

void reliabilityIndex(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"stability.reliability-index");
    const auto index = f.number(fact::kEventsReliabilityIndex);
    if (noteUnavailable(index, r, c, L"the Reliability Monitor index", out) || !index.present()) return;
    FindingParts p;
    p.status = Status::Info;
    p.title = L"Reliability Monitor stability index: " + num(index.value) + L" of 10";
    p.explanation = L"Windows' own score, which drops after crashes and failed updates and recovers over time. It is "
                    L"shown for reference; this check bases its verdicts on the events themselves.";
    p.evidence = evidenceFrom({index.property});
    appendDetailEvidence(c, fact::kEventsReliabilityIndex, p.evidence);
    out.push_back(makeFinding(r, c, std::move(p)));
}

bool isEventSource(const Component& c) { return c.category == Category::Stability; }

}  // namespace

std::span<const RuleInfo> stabilityRules() { return kRules; }

void evaluateStability(const Report& report, std::vector<Finding>& out) {
    constexpr double kNever = 1e300;  // "No confirmed threshold" for rules that stay at possible.
    for (const Component& c : report.components) {
        if (!isEventSource(c)) continue;
        const Facts f(c);
        countRule({L"stability.whea", fact::kEventsWhea, L"uncorrected hardware error report(s) from Windows (WHEA)",
                   L"Windows logged errors that the hardware itself detected (for example in the processor, memory "
                   L"or PCIe bus). Unlike software crashes, these point to a hardware or power problem, or to an "
                   L"unstable overclock.",
                   L"Undo any overclock, update the BIOS and chipset drivers, check cooling and power, and test the memory.",
                   1, 1},
                  c, f, out);
        countRule({L"stability.bugchecks", fact::kEventsBugchecks, L"blue screen(s)",
                   L"Windows stopped because of a fatal error. One can be a driver or software fault; repeated ones "
                   L"suggest a hardware or driver problem that is still there.",
                   L"Update drivers and Windows; if it keeps happening, check memory and storage health.", 1,
                   threshold::kRepeatedCrashCount},
                  c, f, out);
        countRule({L"stability.unexpected-shutdowns", fact::kEventsUnexpectedShutdowns, L"unexpected shutdown(s)",
                   L"The computer lost power or stopped without shutting down properly, and Windows does not record why. Common "
                   L"causes are a power outage or cut, a held power button or forced reset, a system freeze or "
                   L"crash, and power supply (PSU) or overheating problems. Blue screens are counted separately.",
                   L"If you know the power went out at those times, you can ignore this; if outages happen often, a "
                   L"UPS (battery backup) protects the PC and your files. Otherwise, check the power cable and "
                   L"outlet, and look at temperatures under load.", 1,
                   threshold::kRepeatedCrashCount},
                  c, f, out);
        countRule({L"stability.disk-errors", fact::kEventsDiskErrors, L"disk error report(s)",
                   L"Windows logged problems talking to a drive, such as timeouts, bad blocks or resets. Possible "
                   L"causes are a failing drive, a loose cable or a power issue.",
                   L"Back up important data and check the drive's health details and cables.", 1, kNever},
                  c, f, out);
        countRule({L"stability.filesystem-corruption", fact::kEventsFsCorruption, L"file system corruption report(s)",
                   L"Windows detected damage in the NTFS structures on a volume. This can follow a crash or power loss, "
                   L"or point to a failing drive.",
                   L"Back up your data and run a disk check (chkdsk) on the affected volume.", 1, 1},
                  c, f, out);
        countRule({L"stability.gpu-resets", fact::kEventsGpuResets, L"graphics driver reset(s)",
                   L"The graphics driver stopped responding and Windows restarted it (a TDR). Causes include driver "
                   L"bugs, overheating or unstable graphics overclocks.",
                   L"Update the graphics driver, check GPU temperature and remove any overclock.", 1,
                   threshold::kRepeatedCrashCount},
                  c, f, out);
        countRule({L"stability.whea-corrected", fact::kEventsWheaCorrected,
                   L"corrected hardware error report(s) from Windows (WHEA)",
                   L"The hardware detected and fixed errors on its own (for example a memory or PCIe bit error). An "
                   L"occasional one is normal; a steady stream can be an early sign of failing or unstable hardware.",
                   L"If the count keeps growing, check which error source repeats, undo any overclock and update the BIOS.",
                   threshold::kFrequentCorrectedHardwareErrors, kNever, 1},
                  c, f, out);
        countRule({L"stability.app-crashes", fact::kEventsAppCrashes, L"application crash(es)",
                   L"Programs closed because of an error. This usually points to the program itself; the evidence "
                   L"lists which ones.",
                   L"If one program crashes repeatedly, update or reinstall it.", kNever, kNever, 1},
                  c, f, out);
        countRule({L"stability.app-hangs", fact::kEventsAppHangs, L"application hang(s)",
                   L"Programs stopped responding and were closed. The evidence lists which ones.",
                   L"If one program hangs repeatedly, update or reinstall it.", kNever, kNever, 1},
                  c, f, out);
        reliabilityIndex(c, f, out);
    }
}

void evaluateCorrelations(const Report& report, std::vector<Finding>& findings) {
    // Disk errors in the event log + damage the drive reports itself = confirmed drive problem.
    std::vector<Finding> added;
    for (const Component& c : report.components) {
        if (!isEventSource(c)) continue;
        const Facts f(c);
        const auto errors = f.number(fact::kEventsDiskErrors);
        if (!errors.present() || errors.value <= 0) continue;

        std::vector<const Finding*> damage;
        for (const Finding& s : findings)
            if (s.category == Category::Storage && s.tags.has(Tag::Wear) &&
                (s.status == Status::Possible || s.status == Status::Confirmed))
                damage.push_back(&s);
        if (damage.empty()) continue;

        FindingParts p;
        p.status = Status::Confirmed;
        p.tags = TagSet{Tag::Wear};
        p.title = L"Disk errors in the event log match damage the drive reports";
        p.explanation = L"Windows logged " + num(errors.value) + L" disk error report(s), and the drive's own health "
                        L"data also shows problems. Two independent sources agreeing makes a failing drive much more "
                        L"likely than either alone.";
        p.recommendation = L"Back up your data now and replace the affected drive.";
        p.evidence = evidenceFrom({errors.property});
        for (const Finding* s : damage) p.evidence.push_back({s->subject, s->title});
        added.push_back(makeFinding(rule(L"stability.correlation.disk-errors-and-drive-damage"), c, std::move(p)));
    }
    for (Finding& f : added) findings.push_back(std::move(f));
}

}  // namespace pchc::rules
