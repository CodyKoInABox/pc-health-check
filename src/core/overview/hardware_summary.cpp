#include "core/overview/hardware_summary.h"

#include <algorithm>
#include <cmath>

#include "core/format.h"
#include "core/text.h"

namespace pchc::overview {
namespace {

constexpr wchar_t kCpuRegistry[] = L"Registry: HKLM\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
constexpr wchar_t kCpuSmbios[] = L"SMBIOS processor information";

TextCandidate registryCandidate(const Result<std::wstring>& v) { return {kCpuRegistry, v}; }

std::vector<SmbiosProcessor> populatedProcessors(const Result<SmbiosTable>& smbios) {
    std::vector<SmbiosProcessor> out;
    if (!smbios) return out;
    for (const SmbiosProcessor& p : processors(*smbios))
        if (p.socketPopulated) out.push_back(p);
    return out;
}

void addUnique(std::vector<std::wstring>& list, const std::wstring& s) {
    if (std::find(list.begin(), list.end(), s) == list.end()) list.push_back(s);
}

std::wstring joinAnd(const std::vector<std::wstring>& v) { return join(v, L" and "); }

}  // namespace

CpuSummary summarizeCpu(const CpuRaw& raw) {
    CpuSummary s;
    const auto procs = populatedProcessors(raw.smbios);
    const std::wstring smbiosWhy = raw.smbios ? L"no populated processor socket in the SMBIOS table" : raw.smbios.error();
    auto smbiosText = [&](auto member) {
        if (procs.empty()) return TextCandidate{kCpuSmbios, Result<std::wstring>::fail(smbiosWhy)};
        const std::optional<std::wstring>& f = procs[0].*member;
        return f ? TextCandidate{kCpuSmbios, *f} : TextCandidate{kCpuSmbios, Result<std::wstring>::fail(L"field not reported by the firmware")};
    };
    s.name = pickText({registryCandidate(raw.brand), smbiosText(&SmbiosProcessor::version)});
    s.vendor = pickText({registryCandidate(raw.vendor), smbiosText(&SmbiosProcessor::manufacturer)});
    s.identifier = pickText({registryCandidate(raw.identifier)});

    s.nominalMHz = raw.nominalMHz.ok() && *raw.nominalMHz > 0
                       ? raw.nominalMHz
                       : Result<std::int64_t>::fail(raw.nominalMHz.ok() ? L"the registry reports a clock of 0 MHz" : raw.nominalMHz.error());
    s.maxMHz = Result<std::int64_t>::fail(procs.empty() ? smbiosWhy : L"the firmware does not report a maximum speed");
    if (!procs.empty() && procs[0].maxSpeedMHz && *procs[0].maxSpeedMHz > 0) s.maxMHz = static_cast<std::int64_t>(*procs[0].maxSpeedMHz);

    const bool topologyUsable = raw.topology && raw.topology->logicalProcessors > 0 && raw.topology->physicalCores > 0;
    if (topologyUsable) {
        s.countsSource = L"GetLogicalProcessorInformationEx";
        s.sockets = static_cast<std::int64_t>(raw.topology->packages);
        s.cores = static_cast<std::int64_t>(raw.topology->physicalCores);
        s.threads = static_cast<std::int64_t>(raw.topology->logicalProcessors);
        if (raw.topology->performanceCores > 0 && raw.topology->efficientCores > 0)
            s.hybridLayout = std::to_wstring(raw.topology->performanceCores) + L" performance + " +
                             std::to_wstring(raw.topology->efficientCores) + L" efficient cores";
    } else {
        std::uint64_t cores = 0, threads = 0;
        bool complete = !procs.empty();
        for (const SmbiosProcessor& p : procs) {
            if (p.cores && p.threads) {
                cores += p.enabledCores ? *p.enabledCores : *p.cores;
                threads += *p.threads;
            } else {
                complete = false;
            }
        }
        const std::wstring topologyWhy = raw.topology ? L"the reported topology is empty" : raw.topology.error();
        if (complete) {
            s.countsSource = kCpuSmbios;
            s.sockets = static_cast<std::int64_t>(procs.size());
            s.cores = static_cast<std::int64_t>(cores);
            s.threads = static_cast<std::int64_t>(threads);
        } else {
            const std::wstring why = L"GetLogicalProcessorInformationEx: " + topologyWhy + L"; SMBIOS: " +
                                     (procs.empty() ? smbiosWhy : std::wstring(L"core or thread count not reported"));
            s.sockets = s.cores = s.threads = Result<std::int64_t>::fail(why);
        }
    }
    return s;
}

MemorySummary summarizeMemory(const MemoryRaw& raw) {
    MemorySummary m;
    if (raw.status) {
        m.usableGiB = bytesToGiB(raw.status->totalPhysicalBytes);
        m.availableGiB = bytesToGiB(raw.status->availablePhysicalBytes);
        m.loadPercent = static_cast<std::int64_t>(raw.status->loadPercent);
        if (raw.status->commitLimitBytes > 0 && raw.status->commitAvailableBytes <= raw.status->commitLimitBytes) {
            const double used = static_cast<double>(raw.status->commitLimitBytes - raw.status->commitAvailableBytes);
            m.commitPercent = std::round(used / static_cast<double>(raw.status->commitLimitBytes) * 1000.0) / 10.0;
        } else {
            m.commitPercent = Result<double>::fail(L"Windows reported no usable commit limit");
        }
    } else {
        m.commitPercent = Result<double>::fail(raw.status.error());
        m.usableGiB = m.availableGiB = Result<double>::fail(raw.status.error());
        m.loadPercent = Result<std::int64_t>::fail(raw.status.error());
    }

    const std::wstring noSmbios = raw.smbios.error();
    m.installedGiB = Result<double>::fail(noSmbios);
    m.slotsTotal = m.slotsPopulated = Result<std::int64_t>::fail(noSmbios);
    m.type = m.speed = Result<std::wstring>::fail(noSmbios);
    m.ecc = Result<bool>::fail(noSmbios);
    m.ratedMTs = m.configuredMTs = Result<std::int64_t>::fail(noSmbios);
    if (!raw.smbios) return m;

    const auto devices = memoryDevices(*raw.smbios);
    const auto arrays = memoryArrays(*raw.smbios);
    if (devices.empty()) {
        const std::wstring why = L"the SMBIOS table has no memory device structures";
        m.installedGiB = Result<double>::fail(why);
        m.slotsTotal = m.slotsPopulated = Result<std::int64_t>::fail(why);
        m.type = m.speed = Result<std::wstring>::fail(why);
        m.ecc = Result<bool>::fail(why);
        m.ratedMTs = m.configuredMTs = Result<std::int64_t>::fail(why);
        return m;
    }

    std::vector<const SmbiosMemoryDevice*> populated;
    std::size_t unknownState = 0;
    for (const SmbiosMemoryDevice& d : devices) {
        if (d.populated.has_value() && *d.populated) populated.push_back(&d);
        else if (!d.populated.has_value()) ++unknownState;
    }

    // Slots: the memory arrays' declared slot count when the firmware gives one for system
    // memory, otherwise the number of device structures.
    std::int64_t declaredSlots = 0;
    for (const SmbiosMemoryArray& a : arrays)
        if (a.use == L"System memory" && a.deviceSlots) declaredSlots += *a.deviceSlots;
    m.slotsTotal = declaredSlots > 0 ? declaredSlots : static_cast<std::int64_t>(devices.size());
    if (unknownState == 0) m.slotsPopulated = static_cast<std::int64_t>(populated.size());
    else m.slotsPopulated = Result<std::int64_t>::fail(std::to_wstring(unknownState) + L" slot(s) do not report whether a module is installed");

    std::uint64_t bytes = 0;
    std::size_t sizeUnknown = unknownState;  // A slot of unknown state may hold a module we cannot count.
    for (const SmbiosMemoryDevice* d : populated) {
        if (d->sizeBytes) bytes += *d->sizeBytes;
        else ++sizeUnknown;
    }
    if (sizeUnknown > 0) m.installedGiB = Result<double>::fail(std::to_wstring(sizeUnknown) + L" module slot(s) do not report their size or whether they are populated");
    else if (populated.empty()) m.installedGiB = Result<double>::fail(L"no populated memory module reported by the firmware");
    else m.installedGiB = bytesToGiB(bytes);

    std::vector<std::wstring> types, speeds;
    bool anyEcc = false, eccUnknown = false;
    for (const SmbiosMemoryDevice* d : populated) {
        if (!d->memoryType.empty() && d->memoryType.rfind(L"Unknown", 0) != 0) addUnique(types, d->memoryType);
        const auto speed = d->configuredSpeedMTs ? d->configuredSpeedMTs : d->speedMTs;
        if (speed && *speed > 0) addUnique(speeds, std::to_wstring(*speed));
        if (d->ecc) anyEcc = anyEcc || *d->ecc;
        else eccUnknown = true;
    }
    if (populated.empty()) {
        const std::wstring why = L"no populated memory module reported by the firmware";
        m.type = m.speed = Result<std::wstring>::fail(why);
        m.ecc = Result<bool>::fail(why);
        m.ratedMTs = m.configuredMTs = Result<std::int64_t>::fail(why);
        return m;
    }

    // The slowest module sets the pace, so compare the slowest rated with the slowest running
    // speed. If any module does not report the figure, say so instead of using a partial one.
    auto slowest = [&](auto member, const wchar_t* what) {
        std::int64_t best = 0;
        std::size_t missing = 0;
        for (const SmbiosMemoryDevice* d : populated) {
            const auto& v = d->*member;
            if (!v || *v == 0) {
                ++missing;
            } else if (best == 0 || static_cast<std::int64_t>(*v) < best) {
                best = static_cast<std::int64_t>(*v);
            }
        }
        if (missing > 0 || best == 0)
            return Result<std::int64_t>::fail(std::wstring(what) + L" is not reported by " + std::to_wstring(missing) +
                                              L" of " + std::to_wstring(populated.size()) + L" populated module(s)");
        return Result<std::int64_t>(best);
    };
    m.ratedMTs = slowest(&SmbiosMemoryDevice::speedMTs, L"The rated speed");
    m.configuredMTs = slowest(&SmbiosMemoryDevice::configuredSpeedMTs, L"The configured speed");
    if (types.empty()) m.type = Result<std::wstring>::fail(L"the firmware does not report the memory type");
    else m.type = types.size() == 1 ? types[0] : L"Mixed: " + joinAnd(types);
    if (speeds.empty()) m.speed = Result<std::wstring>::fail(L"the firmware does not report the memory speed");
    else m.speed = joinAnd(speeds) + L" MT/s" + (speeds.size() > 1 ? L" (mixed)" : L"");
    if (anyEcc) m.ecc = true;
    else if (eccUnknown) m.ecc = Result<bool>::fail(L"module data widths are not reported, so ECC cannot be determined");
    else m.ecc = false;
    return m;
}

}  // namespace pchc::overview
