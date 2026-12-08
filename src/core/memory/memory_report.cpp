#include "core/memory/memory_report.h"

#include <algorithm>
#include <cmath>

#include "core/format.h"
#include "core/memory/channels.h"
#include "core/memory/diagnostics.h"
#include "core/memory/part_number.h"
#include "core/rules/facts.h"
#include "core/rules/thresholds.h"

namespace pchc::memory {
namespace {

namespace fact = rules::fact;

constexpr wchar_t kSmbios17[] = L"SMBIOS type 17 (Memory Device)";
constexpr wchar_t kSmbios16[] = L"SMBIOS type 16/17";
constexpr wchar_t kPerfInfo[] = L"GetPerformanceInfo";
constexpr wchar_t kReserved[] = L"GetPhysicallyInstalledSystemMemory - GetPerformanceInfo PhysicalTotal";
constexpr wchar_t kPagingKey[] = L"Registry: HKLM\\SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management (PagingFiles)";
constexpr wchar_t kPageUsage[] = L"WMI Win32_PageFileUsage";
constexpr wchar_t kEvents[] = L"System event log: MemoryDiagnostics-Results";

Property prop(std::wstring key, Value value, std::wstring source, std::wstring unit = L"") {
    return Property{std::move(key), std::move(value), std::move(unit), std::move(source)};
}

Value gib(std::uint64_t bytes, int decimals = 1) {
    const double scale = std::pow(10.0, decimals);
    return std::round(bytesToGiB(bytes) * scale) / scale;
}

Finding finding(std::wstring ruleId, Status status, TagSet tags, std::wstring subject, std::wstring title, std::wstring explanation,
                std::vector<Evidence> evidence, std::wstring recommendation = L"") {
    Finding f;
    f.ruleId = std::move(ruleId);
    f.category = Category::Memory;
    f.status = status;
    f.tags = tags;
    f.subject = std::move(subject);
    f.title = std::move(title);
    f.explanation = std::move(explanation);
    f.recommendation = std::move(recommendation);
    f.evidence = std::move(evidence);
    return f;
}

Value text(const std::optional<std::wstring>& s, const wchar_t* missing = L"not reported by the firmware") {
    if (!s || s->empty()) return Unavailable{missing};
    if (isOemPlaceholder(*s)) return Unavailable{L"not filled in by the manufacturer (\"" + *s + L"\")"};
    return *s;
}

template <class T>
Value num(const std::optional<T>& v, const wchar_t* missing = L"not reported by the firmware") {
    if (!v || *v == 0) return Unavailable{missing};
    return static_cast<std::int64_t>(*v);
}

std::wstring slotName(const SmbiosMemoryDevice& d, std::size_t index) {
    std::wstring s = d.deviceLocator.value_or(L"");
    if (d.bankLocator && !d.bankLocator->empty() && !isOemPlaceholder(*d.bankLocator)) s += (s.empty() ? L"" : L" / ") + *d.bankLocator;
    return s.empty() ? L"Module " + std::to_wstring(index + 1) : s;
}

Component moduleComponent(const SmbiosMemoryDevice& d, std::size_t index) {
    Component c{L"memory/module/" + std::to_wstring(index), Category::Memory, L"Module " + slotName(d, index), {}};
    auto& p = c.properties;
    p.push_back(prop(L"memory.module_slot", slotName(d, index), kSmbios17));
    p.push_back(prop(L"memory.module_manufacturer", text(d.manufacturer), kSmbios17));
    p.push_back(prop(L"memory.module_part_number", text(d.partNumber), kSmbios17));
    p.push_back(prop(L"memory.module_size_gib", d.sizeBytes ? gib(*d.sizeBytes, 2) : Value(Unavailable{L"not reported by the firmware"}), kSmbios17, L"GiB"));
    p.push_back(prop(L"memory.module_type", d.memoryType.empty() || d.memoryType.rfind(L"Unknown", 0) == 0
                                                 ? Value(Unavailable{L"not reported by the firmware"})
                                                 : Value(d.memoryType),
                     kSmbios17));
    p.push_back(prop(L"memory.module_form_factor", d.formFactor.empty() ? Value(Unavailable{L"not reported by the firmware"}) : Value(d.formFactor), kSmbios17));
    p.push_back(prop(L"memory.module_rated_mts", num(d.speedMTs), kSmbios17, L"MT/s"));
    p.push_back(prop(L"memory.module_configured_mts", num(d.configuredSpeedMTs), kSmbios17, L"MT/s"));
    p.push_back(prop(L"memory.module_rank", num(d.rank), kSmbios17));
    p.push_back(prop(L"memory.module_voltage_mv", num(d.configuredVoltageMv), kSmbios17, L"mV"));
    p.push_back(prop(L"memory.module_ecc", d.ecc ? Value(*d.ecc) : Value(Unavailable{L"the firmware does not report the bus widths"}), kSmbios17));
    return c;
}

// [heuristic] Every module's part number names a faster kit speed than the one it runs at: the
// XMP / EXPO profile is probably off. SMBIOS only reports the JEDEC speed, so the part number is
// the only evidence, and the verdict stays at possible.
void addKitSpeed(const std::vector<SmbiosMemoryDevice>& populated, MemoryReport& out) {
    if (populated.empty()) return;
    std::uint32_t kit = 0, running = 0;
    std::vector<Evidence> ev;
    for (const auto& d : populated) {
        const auto speed = d.partNumber ? kitSpeedFromPartNumber(*d.partNumber) : std::nullopt;
        if (!speed || !d.configuredSpeedMTs || *d.configuredSpeedMTs == 0) return;  // Every module must tell.
        kit = kit == 0 ? *speed : std::min(kit, *speed);
        running = std::max(running, static_cast<std::uint32_t>(*d.configuredSpeedMTs));
        ev.push_back({kSmbios17, d.deviceLocator.value_or(L"?") + L": part number " + *d.partNumber + L" (" + std::to_wstring(*speed) +
                                     L" MT/s kit), running at " + std::to_wstring(*d.configuredSpeedMTs) + L" MT/s"});
    }
    if (kit <= running) return;
    const std::wstring kitText = std::to_wstring(kit) + L" MT/s", runText = std::to_wstring(running) + L" MT/s";
    out.findings.push_back(finding(
        L"memory.xmp-speed", Status::Possible, TagSet{Tag::Bottleneck, Tag::Misconfiguration}, L"Memory speed",
        L"Memory runs at " + runText + L"; its part number is a " + kitText + L" kit (XMP / EXPO probably off)",
        L"The modules' part number is the maker's name for a " + kitText + L" kit, but they run at " + runText +
            L", the standard (JEDEC) speed they also report to the firmware. Kits only reach their advertised speed when the "
            L"XMP / EXPO profile is enabled in the BIOS, so it is probably off. This is read from the part number, so it is "
            L"likely, not certain; the processor or motherboard may also not support the faster speed.",
        std::move(ev),
        L"If you want the extra speed, enable XMP (Intel) or EXPO / DOCP (AMD) in the BIOS. It sets the kit's own speed, "
        L"timings and voltage; this tool never changes it."));
}

void addModulesAndLayout(const MemoryRaw& raw, MemoryReport& out) {
    Component layout{L"memory/layout", Category::Memory, L"Memory layout", {}};
    if (!raw.smbios) {
        layout.properties.push_back(prop(L"memory.modules_installed", Unavailable{raw.smbios.error()}, kSmbios17));
        out.components.push_back(std::move(layout));
        return;
    }
    const auto& devices = raw.smbios->devices;
    std::vector<SmbiosMemoryDevice> populated;
    std::wstring empty;
    for (std::size_t i = 0; i < devices.size(); ++i) {
        const auto& d = devices[i];
        if (d.populated.value_or(false)) {
            out.components.push_back(moduleComponent(d, populated.size()));
            populated.push_back(d);
        } else if (d.populated.has_value()) {
            empty += (empty.empty() ? L"" : L", ") + slotName(d, i);
        }
    }
    unsigned slots = 0;
    for (const auto& a : raw.smbios->arrays)
        if (a.use == L"System memory" && a.deviceSlots) slots += *a.deviceSlots;
    if (slots == 0) slots = static_cast<unsigned>(devices.size());

    auto& p = layout.properties;
    p.push_back(prop(L"memory.modules_installed",
                     devices.empty() ? Value(Unavailable{L"the SMBIOS table has no memory device structures"})
                                     : Value(static_cast<std::int64_t>(populated.size())),
                     kSmbios17));
    p.push_back(prop(L"memory.slots_total", slots ? Value(static_cast<std::int64_t>(std::max<std::size_t>(slots, populated.size())))
                                                   : Value(Unavailable{L"not reported by the firmware"}),
                     kSmbios16));
    p.push_back(prop(L"memory.empty_slots",
                     devices.empty() ? Value(Unavailable{L"the SMBIOS table has no memory device structures"})
                     : empty.empty() ? Value(std::wstring(L"None"))
                                     : Value(empty),
                     kSmbios17));

    const auto ch = inferChannels(populated, slots);
    p.push_back(prop(L"memory.channel_layout", ch ? Value(describeLayout(*ch)) : Value(Unavailable{ch.error()}),
                     L"Inferred from SMBIOS slot names (heuristic)"));
    if (ch) {
        std::vector<Evidence> ev;
        for (const auto& d : populated)
            ev.push_back({kSmbios17, L"populated: " + d.deviceLocator.value_or(L"?") + L" / " + d.bankLocator.value_or(L"?")});
        if (!empty.empty()) ev.push_back({kSmbios17, L"empty: " + empty});
        if (singleChannelWithFreeSlots(*ch)) {
            out.findings.push_back(finding(
                L"memory.channels", Status::Possible, TagSet{Tag::Bottleneck}, L"Memory layout",
                L"Memory probably runs in single-channel mode",
                L"Judging by the slot names, every installed module sits on the same memory channel while other slots are "
                L"free. Single-channel memory has about half the bandwidth of dual-channel, which slows integrated graphics "
                L"and memory-heavy work. Slot names are not always reliable, so this is only likely, not certain.",
                std::move(ev),
                L"Check the motherboard manual for the slots to use for dual-channel, or add a matching module."));
        } else {
            out.findings.push_back(finding(L"memory.channels", Status::Info, {}, L"Memory layout", describeLayout(*ch),
                                           L"Inferred from the firmware's slot names; boards do not report channels directly.",
                                           std::move(ev)));
        }
    }

    addKitSpeed(populated, out);

    // Mixed modules work, but often at the slowest common speed and sometimes less stably.
    if (populated.size() >= 2) {
        bool mixed = false;
        for (const auto& d : populated)
            mixed = mixed || d.partNumber != populated[0].partNumber || d.sizeBytes != populated[0].sizeBytes ||
                    d.speedMTs != populated[0].speedMTs;
        p.push_back(prop(L"memory.modules_matched", !mixed, kSmbios17));
        if (mixed) {
            std::vector<Evidence> ev;
            for (const auto& d : populated)
                ev.push_back({kSmbios17, d.deviceLocator.value_or(L"?") + L": " + d.partNumber.value_or(L"?") + L", " +
                                             (d.sizeBytes ? formatDecimal(bytesToGiB(*d.sizeBytes), 0) + L" GiB" : std::wstring(L"? GiB")) + L", " +
                                             (d.speedMTs ? std::to_wstring(*d.speedMTs) + L" MT/s" : std::wstring(L"? MT/s"))});
            out.findings.push_back(finding(L"memory.mixed-modules", Status::Info, {}, L"Memory layout",
                                           L"The installed memory modules are not identical",
                                           L"Different part numbers, sizes or speeds usually work, but the memory then runs at "
                                           L"the settings all modules support and mixed kits are a common cause of instability "
                                           L"with XMP/EXPO profiles.",
                                           std::move(ev)));
        }
    }
    out.components.push_back(std::move(layout));
}

void addCommitAndPageFile(const MemoryRaw& raw, MemoryReport& out) {
    Component c{L"memory/commit", Category::Memory, L"Commit and page file", {}};
    auto& p = c.properties;
    if (raw.performance) {
        const auto& pi = *raw.performance;
        p.push_back(prop(L"memory.commit_used_gib", gib(pi.commitTotalBytes), kPerfInfo, L"GiB"));
        p.push_back(prop(L"memory.commit_limit_gib", gib(pi.commitLimitBytes), kPerfInfo, L"GiB"));
        // A peak below the current charge means the system does not track it (seen under Wine).
        const bool peakValid = pi.commitPeakBytes >= pi.commitTotalBytes && pi.commitPeakBytes > 0;
        p.push_back(prop(L"memory.commit_peak_gib",
                         peakValid ? gib(pi.commitPeakBytes) : Value(Unavailable{L"the reported peak is below the current charge, so it is not tracked here"}),
                         kPerfInfo, L"GiB"));
        if (peakValid && pi.commitLimitBytes > 0) {
            const double peakPct = std::round(1000.0 * static_cast<double>(pi.commitPeakBytes) / static_cast<double>(pi.commitLimitBytes)) / 10.0;
            p.push_back(prop(L"memory.commit_peak_pct", peakPct, kPerfInfo, L"%"));
            // A peak above today's limit is real: the page file had grown to make room and shrank again.
            const bool pastLimit = pi.commitPeakBytes > pi.commitLimitBytes;
            if (peakPct >= rules::threshold::kCommitPctPossible)
                out.findings.push_back(finding(
                    L"memory.commit-peak", Status::Possible, TagSet{Tag::Bottleneck}, L"Commit and page file",
                    pastLimit ? L"Memory commit reached its limit since Windows started (peak " + formatDecimal(peakPct, 1) +
                                    L" % of today's limit)"
                              : L"Memory commit came close to its limit since Windows started (" + formatDecimal(peakPct, 1) + L" %)",
                    pastLimit ? std::wstring(L"The peak is higher than the limit is now, which happens when programs had reserved "
                                             L"all the memory Windows could hand out (RAM plus page file) and Windows grew the page "
                                             L"file to make room; it has shrunk again since. At the limit, allocations fail and "
                                             L"programs can crash or refuse to open.")
                              : std::wstring(L"At its peak, programs had reserved nearly all the memory Windows can hand out (RAM plus "
                                             L"page file). Near the limit, allocations fail and programs can crash or refuse to open."),
                    {{kPerfInfo, L"peak " + formatDecimal(bytesToGiB(pi.commitPeakBytes), 1) + L" GiB of a " +
                                     formatDecimal(bytesToGiB(pi.commitLimitBytes), 1) + L" GiB limit"}},
                    L"Close memory-hungry programs, let Windows manage the page file size, or add RAM."));
        }
    } else {
        p.push_back(prop(L"memory.commit_used_gib", Unavailable{raw.performance.error()}, kPerfInfo, L"GiB"));
    }

    // Hardware-reserved: installed (firmware) minus what Windows can use.
    Value reserved = Unavailable{!raw.installedKB ? raw.installedKB.error() : raw.performance.ok() ? L"" : raw.performance.error()};
    if (raw.installedKB && raw.performance) {
        const std::uint64_t installed = *raw.installedKB * 1024;
        const std::uint64_t visible = raw.performance->physicalTotalBytes;
        if (installed >= visible) {
            const std::uint64_t r = installed - visible;
            reserved = static_cast<std::int64_t>(r / (1024 * 1024));
            if (r >= kHardwareReservedInfoBytes)
                out.findings.push_back(finding(
                    L"memory.hardware-reserved", Status::Info, {}, L"Commit and page file",
                    formatDecimal(bytesToGiB(r), 1) + L" GiB of the installed memory is reserved by hardware",
                    L"This memory is set aside before Windows starts, usually for integrated graphics or by the firmware, "
                    L"and Windows cannot use it. Integrated graphics commonly reserve up to 2 GB; much more can mean a "
                    L"firmware setting (graphics memory size, memory remap) is set unusually.",
                    {{kReserved, formatDecimal(bytesToGiB(installed), 1) + L" GiB installed, " +
                                     formatDecimal(bytesToGiB(visible), 1) + L" GiB usable"}}));
        } else {
            reserved = Unavailable{L"the firmware reports less installed memory than Windows uses"};
        }
    }
    p.push_back(prop(L"memory.hardware_reserved_mib", std::move(reserved), kReserved, L"MiB"));

    if (!raw.pagingFiles) {
        p.push_back(prop(L"memory.pagefile_config", Unavailable{raw.pagingFiles.error()}, kPagingKey));
    } else if (const auto settings = parsePagingFiles(*raw.pagingFiles); !settings) {
        p.push_back(prop(L"memory.pagefile_config", Unavailable{settings.error()}, kPagingKey));
    } else if (settings->empty()) {
        p.push_back(prop(L"memory.pagefile_config", std::wstring(L"No page file"), kPagingKey));
        out.findings.push_back(finding(
            L"memory.no-pagefile", Status::Possible, TagSet{Tag::Misconfiguration}, L"Commit and page file",
            L"No page file is configured",
            L"Without a page file the commit limit equals the installed RAM, so programs fail with out-of-memory errors "
            L"sooner, and Windows cannot write a crash dump after a blue screen (Microsoft: a page file is required for "
            L"most dump types).",
            {{kPagingKey, L"PagingFiles is empty"}},
            L"In System Properties > Advanced > Performance > Virtual memory, choose \"Automatically manage paging file size\"."));
    } else {
        std::wstring text;
        for (const auto& s : *settings) text += (text.empty() ? L"" : L"; ") + describeSetting(s);
        p.push_back(prop(L"memory.pagefile_config", text, kPagingKey));
        // Only fixed sizes can be judged; Windows grows a system-managed page file as needed.
        const bool allCustom = std::all_of(settings->begin(), settings->end(), [](const PageFileSetting& s) { return s.sizing == PageFileSizing::Custom; });
        std::uint64_t maxMB = 0;
        for (const auto& s : *settings) maxMB += s.maximumMB;
        if (allCustom && raw.performance && raw.performance->physicalTotalBytes > 0) {
            const double ramMB = static_cast<double>(raw.performance->physicalTotalBytes) / (1024.0 * 1024.0);
            if (static_cast<double>(maxMB) < ramMB * rules::threshold::kPageFileRamFractionPossible)
                out.findings.push_back(finding(
                    L"memory.pagefile-small", Status::Possible, TagSet{Tag::Misconfiguration}, L"Commit and page file",
                    L"The page file is fixed at " + std::to_wstring(maxMB) + L" MB, small for " + formatDecimal(ramMB / 1024.0, 1) +
                        L" GiB of RAM",
                    L"A fixed page file this small keeps the commit limit close to the installed RAM, so programs can run out "
                    L"of memory early, and it is likely too small for Windows to save a kernel crash dump.",
                    {{kPagingKey, text}},
                    L"In System Properties > Advanced > Performance > Virtual memory, choose \"Automatically manage paging file size\"."));
        }
    }

    if (!raw.pageFileUsage) {
        p.push_back(prop(L"memory.pagefile_usage", Unavailable{raw.pageFileUsage.error()}, kPageUsage));
    } else if (raw.pageFileUsage->empty()) {
        p.push_back(prop(L"memory.pagefile_usage", Unavailable{L"no page file is in use"}, kPageUsage));
    } else {
        std::wstring text;
        for (const auto& u : *raw.pageFileUsage)
            text += (text.empty() ? L"" : L"; ") + u.path + L": " +
                    (u.allocatedMB == 0 ? std::wstring(L"size not reported")
                                        : std::to_wstring(u.currentMB) + L" of " + std::to_wstring(u.allocatedMB) +
                                              L" MB in use (peak " + std::to_wstring(u.peakMB) + L" MB)");
        p.push_back(prop(L"memory.pagefile_usage", text, kPageUsage));
    }
    out.components.push_back(std::move(c));
}

void addDiagnostics(const MemoryRaw& raw, MemoryReport& out) {
    Component c{L"memory/diagnostics", Category::Memory, L"Windows Memory Diagnostic", {}};
    auto& p = c.properties;
    if (!raw.diagnosticEvents) {
        p.push_back(prop(fact::kMemDiagnosticErrors, Unavailable{raw.diagnosticEvents.error()}, kEvents, L"bad pages"));
    } else if (const auto d = latestDiagnostic(*raw.diagnosticEvents); !d) {
        p.push_back(prop(fact::kMemDiagnosticErrors,
                         Unavailable{L"no Windows Memory Diagnostic result in the System log: the test has not been run, or "
                                     L"the log no longer holds it"},
                         kEvents, L"bad pages"));
    } else {
        p.push_back(prop(fact::kMemDiagnosticLastRun, formatUtc(d->timeUnixMs), kEvents));
        if (d->badPages) p.push_back(prop(fact::kMemDiagnosticErrors, *d->badPages, kEvents + std::wstring(L" (event 1101/1102)"), L"bad pages"));
        else if (d->passed) p.push_back(prop(fact::kMemDiagnosticErrors, std::int64_t{0}, kEvents + std::wstring(L" (event 1201)"), L"bad pages"));
        else
            p.push_back(prop(fact::kMemDiagnosticErrors, std::int64_t{1}, kEvents + std::wstring(L" (event 1202; count not recorded)"),
                             L"bad pages (at least)"));
        if (d->untestedPages) p.push_back(prop(L"memory.diagnostic_untested_pages", *d->untestedPages, kEvents));
    }
    out.components.push_back(std::move(c));
}

}  // namespace

MemoryReport buildMemoryReport(const MemoryRaw& raw) {
    MemoryReport out;
    addModulesAndLayout(raw, out);
    addCommitAndPageFile(raw, out);
    addDiagnostics(raw, out);
    return out;
}

}  // namespace pchc::memory
