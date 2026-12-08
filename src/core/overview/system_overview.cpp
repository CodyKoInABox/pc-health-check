#include "core/overview/system_overview.h"

#include "core/format.h"

namespace pchc::overview {
namespace {

constexpr wchar_t kOsKey[] = L"Registry: HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
constexpr wchar_t kTick[] = L"GetTickCount64";
constexpr wchar_t kSecureBootKey[] = L"Registry: HKLM\\SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State";
constexpr wchar_t kFirmwareApi[] = L"GetFirmwareType";
constexpr wchar_t kTbs[] = L"TPM Base Services (Tbsi_GetDeviceInfo)";
constexpr wchar_t kMemApi[] = L"GlobalMemoryStatusEx";
constexpr wchar_t kBiosFallbackSource[] = L"SMBIOS / registry";

template <class T>
Value valueOf(const Result<T>& r) {
    if (!r) return Unavailable{r.error()};
    return Value(r.value());
}

Property prop(std::wstring key, Value value, std::wstring source, std::wstring unit = L"") {
    return Property{std::move(key), std::move(value), std::move(unit), std::move(source)};
}

template <class T>
Property prop(std::wstring key, const Result<T>& r, std::wstring source, std::wstring unit = L"") {
    return prop(std::move(key), valueOf(r), std::move(source), std::move(unit));
}

Property prop(std::wstring key, const SourcedText& t, const wchar_t* fallbackSource) {
    return prop(std::move(key), valueOf(t.value), t.value ? t.source : std::wstring(fallbackSource));
}

Finding finding(std::wstring ruleId, Category category, Status status, std::wstring subject, std::wstring title,
                std::wstring explanation, std::vector<Evidence> evidence = {}, std::wstring recommendation = L"",
                TagSet tags = {}) {
    Finding f;
    f.ruleId = std::move(ruleId);
    f.category = category;
    f.status = status;
    f.tags = tags;
    f.subject = std::move(subject);
    f.title = std::move(title);
    f.explanation = std::move(explanation);
    f.recommendation = std::move(recommendation);
    f.evidence = std::move(evidence);
    return f;
}

Finding unavailableFinding(std::wstring ruleId, Category category, std::wstring subject, std::wstring what, const std::wstring& reason) {
    return finding(std::move(ruleId), category, Status::Unavailable, std::move(subject), what + L" could not be read",
                   L"Nothing was guessed. Reason: " + reason);
}

std::wstring joinNonEmpty(std::initializer_list<std::wstring> parts, const wchar_t* separator) {
    std::wstring out;
    for (const std::wstring& p : parts) {
        if (p.empty()) continue;
        if (!out.empty()) out += separator;
        out += p;
    }
    return out;
}

std::wstring textOr(const Result<std::wstring>& r) { return r ? r.value() : std::wstring(); }

std::wstring describeCpuCounts(const CpuSummary& c) {
    if (!c.cores || !c.threads) return L"";
    std::wstring s = std::to_wstring(*c.cores) + (*c.cores == 1 ? L" core, " : L" cores, ") + std::to_wstring(*c.threads) +
                     (*c.threads == 1 ? L" thread" : L" threads");
    if (c.sockets && *c.sockets > 1) s += L", " + std::to_wstring(*c.sockets) + L" sockets";
    return s;
}

}  // namespace

Result<bool> interpretSecureBoot(const Result<FirmwareMode>& mode, const Result<std::int64_t>& value) {
    if (mode && *mode == FirmwareMode::LegacyBios)
        return Result<bool>::fail(L"Not applicable: this PC starts in legacy BIOS mode, which has no Secure Boot");
    if (value) return *value != 0;
    if (mode)  // UEFI, but Windows published nothing.
        return Result<bool>::fail(L"Windows does not publish a Secure Boot state: the firmware may not support it, or it could not be read (" + value.error() + L")");
    return Result<bool>::fail(value.error());
}

SystemOverview buildSystemOverview(const SystemRaw& raw) {
    SystemOverview out;
    const OsIdentity os = identifyOs(raw.os);
    MachineRaw machineRaw = raw.machine;
    machineRaw.nowUnixMs = raw.nowUnixMs;
    const MachineIdentity machine = identifyMachine(machineRaw);
    const CpuSummary cpu = summarizeCpu(raw.cpu);
    const MemorySummary mem = summarizeMemory(raw.memory);

    // ---- Operating system ------------------------------------------------------------
    Result<std::wstring> lastBoot = Result<std::wstring>::fail(raw.uptimeMs.error());
    Result<std::wstring> uptime = Result<std::wstring>::fail(raw.uptimeMs.error());
    if (raw.uptimeMs) {
        uptime = formatDuration(*raw.uptimeMs / 1000);
        lastBoot = formatUtc(raw.nowUnixMs - *raw.uptimeMs);
    }
    Result<std::wstring> installDate = Result<std::wstring>::fail(os.installUnixMs.error());
    if (os.installUnixMs) installDate = formatUtcDate(*os.installUnixMs) + L" (UTC)";

    Component osC{L"system/os", Category::System, L"Operating system", {}};
    osC.properties = {prop(L"os.name", os.name, kOsKey),
                      prop(L"os.edition", os.edition, kOsKey),
                      prop(L"os.version", os.version, kOsKey),
                      prop(L"os.build", os.build, kOsKey),
                      prop(L"os.install_date", installDate, kOsKey),
                      prop(L"os.last_boot", lastBoot, std::wstring(kTick) + L" and the system clock"),
                      prop(L"os.uptime", uptime, kTick)};
    out.components.push_back(std::move(osC));

    // ---- Computer ----------------------------------------------------------------------
    Component computer{L"system/computer", Category::System, L"Computer", {}};
    computer.properties = {prop(L"computer.name", raw.computerName, L"GetComputerNameExW"),
                           prop(L"computer.manufacturer", machine.manufacturer, kBiosFallbackSource),
                           prop(L"computer.model", machine.model, kBiosFallbackSource),
                           prop(L"computer.chassis", machine.chassis, L"SMBIOS chassis information"),
                           prop(L"board.manufacturer", machine.boardManufacturer, kBiosFallbackSource),
                           prop(L"board.model", machine.boardModel, kBiosFallbackSource)};
    out.components.push_back(std::move(computer));

    // ---- Firmware (Configuration: the rules engine reads bios.age_years from this category) ----
    Result<std::wstring> modeText = Result<std::wstring>::fail(raw.firmwareMode.error());
    if (raw.firmwareMode) modeText = std::wstring(*raw.firmwareMode == FirmwareMode::Uefi ? L"UEFI" : L"Legacy BIOS");
    Component firmware{L"system/firmware", Category::Configuration, L"Firmware (BIOS / UEFI)", {}};
    firmware.properties = {prop(L"firmware.mode", modeText, kFirmwareApi),
                           prop(L"bios.vendor", machine.biosVendor, kBiosFallbackSource),
                           prop(L"bios.version", machine.biosVersion, kBiosFallbackSource),
                           prop(L"bios.date", machine.biosDate, kBiosFallbackSource),
                           prop(L"bios.age_years", machine.biosAgeYears,
                                machine.biosDate.value ? machine.biosDate.source : std::wstring(kBiosFallbackSource), L"years"),
                           prop(L"smbios.version", machine.smbiosVersion, L"SMBIOS table (GetSystemFirmwareTable)")};
    out.components.push_back(std::move(firmware));

    // ---- Platform security (Security: the rules engine reads security.secure_boot here) ----
    const Result<bool> secureBoot = interpretSecureBoot(raw.firmwareMode, raw.uefiSecureBootEnabled);
    Result<bool> tpmPresent = Result<bool>::fail(raw.tpm.error());
    Result<std::wstring> tpmVersion = Result<std::wstring>::fail(raw.tpm.error());
    if (raw.tpm) {
        tpmPresent = raw.tpm->present;
        if (!raw.tpm->present) tpmVersion = Result<std::wstring>::fail(L"No TPM is present");
        else if (raw.tpm->specMajor == 2) tpmVersion = std::wstring(L"2.0");
        else if (raw.tpm->specMajor == 1) tpmVersion = std::wstring(L"1.2");
        else tpmVersion = Result<std::wstring>::fail(L"The TPM did not report its specification version");
    }
    Component security{L"system/platform_security", Category::Security, L"Platform security", {}};
    security.properties = {prop(L"security.secure_boot", secureBoot, kSecureBootKey),
                           prop(L"security.tpm_present", tpmPresent, kTbs),
                           prop(L"security.tpm_version", tpmVersion, kTbs)};
    out.components.push_back(std::move(security));

    // ---- Processor ---------------------------------------------------------------------
    Component cpuC{L"system/cpu", Category::Processor, L"Processor", {}};
    cpuC.properties = {prop(L"cpu.name", cpu.name, L"Registry / SMBIOS"),
                       prop(L"cpu.vendor", cpu.vendor, L"Registry / SMBIOS"),
                       prop(L"cpu.identifier", cpu.identifier, L"Registry: HKLM\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0"),
                       prop(L"cpu.nominal_mhz", cpu.nominalMHz, L"Registry: HKLM\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"MHz"),
                       prop(L"cpu.max_mhz", cpu.maxMHz, L"SMBIOS processor information", L"MHz")};
    const std::wstring countsSource = cpu.countsSource.empty() ? L"GetLogicalProcessorInformationEx / SMBIOS" : cpu.countsSource;
    cpuC.properties.push_back(prop(L"cpu.sockets", cpu.sockets, countsSource));
    cpuC.properties.push_back(prop(L"cpu.cores", cpu.cores, countsSource));
    cpuC.properties.push_back(prop(L"cpu.threads", cpu.threads, countsSource));
    if (cpu.hybridLayout) cpuC.properties.push_back(prop(L"cpu.hybrid_layout", Value(*cpu.hybridLayout), countsSource));
    out.components.push_back(std::move(cpuC));

    // ---- Memory ------------------------------------------------------------------------
    const wchar_t* smbiosMem = L"SMBIOS memory device information";
    Component memC{L"system/memory", Category::Memory, L"Memory", {}};
    memC.properties = {prop(L"memory.installed_gib", mem.installedGiB, smbiosMem, L"GiB"),
                       prop(L"memory.usable_gib", mem.usableGiB, kMemApi, L"GiB"),
                       prop(L"memory.available_gib", mem.availableGiB, kMemApi, L"GiB"),
                       prop(L"memory.load_pct", mem.loadPercent, kMemApi, L"%"),
                       prop(L"memory.slots_total", mem.slotsTotal, smbiosMem),
                       prop(L"memory.slots_populated", mem.slotsPopulated, smbiosMem),
                       prop(L"memory.type", mem.type, smbiosMem),
                       prop(L"memory.speed", mem.speed, smbiosMem),
                       prop(L"memory.rated_mhz", mem.ratedMTs, smbiosMem, L"MT/s"),
                       prop(L"memory.configured_mhz", mem.configuredMTs, smbiosMem, L"MT/s"),
                       prop(L"memory.commit_pct", mem.commitPercent, kMemApi, L"%"),
                       prop(L"memory.ecc", mem.ecc, smbiosMem)};
    out.components.push_back(std::move(memC));

    // ---- Findings (descriptive: judgements about these facts belong to the rules engine) ----
    auto& f = out.findings;

    // Operating system
    if (os.name) {
        const std::wstring title = joinNonEmpty({*os.name, textOr(os.version)}, L" ") + (os.build ? L", build " + *os.build : L"");
        std::wstring why = L"This is the Windows installation the check-up ran on.";
        if (os.installUnixMs) why += L" It was installed on " + formatUtcDate(*os.installUnixMs) + L" (UTC); upgrades keep the original date.";
        else why += L" The installation date could not be read: " + os.installUnixMs.error() + L".";
        f.push_back(finding(L"system.os", Category::System, Status::Info, L"Operating system", title, why,
                            {{kOsKey, L"ProductName/EditionID/DisplayVersion/CurrentBuildNumber/UBR"}}));
    } else {
        f.push_back(unavailableFinding(L"system.os", Category::System, L"Operating system", L"The Windows version", os.name.error()));
    }

    // Uptime
    if (raw.uptimeMs) {
        f.push_back(finding(L"system.uptime", Category::System, Status::Info, L"Operating system",
                            L"Running for " + *uptime + L", since " + *lastBoot,
                            L"Time since Windows started. With Fast Startup (the default for Shut down) the counter can run "
                            L"past a shutdown, so a long uptime does not always mean the PC was left on; only Restart "
                            L"starts it from zero.",
                            {{kTick, L"uptime " + std::to_wstring(*raw.uptimeMs / 1000) + L" s"}}));
    } else {
        f.push_back(unavailableFinding(L"system.uptime", Category::System, L"Operating system", L"The uptime", raw.uptimeMs.error()));
    }

    // Computer
    {
        const std::wstring name = joinNonEmpty({textOr(machine.manufacturer.value), textOr(machine.model.value)}, L" ");
        if (!name.empty()) {
            const std::wstring chassis = machine.chassis.value ? L" (" + *machine.chassis.value + L")" : L"";
            std::wstring why = L"Maker and model as reported by the firmware.";
            if (!machine.manufacturer.value) why += L" Maker unavailable: " + machine.manufacturer.value.error() + L".";
            if (!machine.model.value) why += L" Model unavailable: " + machine.model.value.error() + L".";
            f.push_back(finding(L"system.machine", Category::System, Status::Info, L"Computer", name + chassis, why,
                                {{machine.model.value ? machine.model.source : machine.manufacturer.source, name}}));
        } else {
            f.push_back(unavailableFinding(L"system.machine", Category::System, L"Computer", L"The computer maker and model",
                                           L"maker: " + machine.manufacturer.value.error() + L"; model: " + machine.model.value.error()));
        }
    }

    // Firmware mode and version (age is a fact for the rules engine, not repeated here)
    {
        const std::wstring mode = raw.firmwareMode ? std::wstring(*raw.firmwareMode == FirmwareMode::Uefi ? L"UEFI firmware" : L"Legacy BIOS firmware") : L"";
        const std::wstring version = machine.biosVersion.value ? L"version " + *machine.biosVersion.value : L"";
        const std::wstring date = machine.biosDate.value ? L"dated " + *machine.biosDate.value : L"";
        const std::wstring title = joinNonEmpty({mode, joinNonEmpty({version, date}, L", ")}, L", ");
        if (!title.empty()) {
            std::wstring why = L"The firmware that starts the computer before Windows.";
            if (!raw.firmwareMode) why += L" Boot mode unavailable: " + raw.firmwareMode.error() + L".";
            if (!machine.biosVersion.value) why += L" Version unavailable: " + machine.biosVersion.value.error() + L".";
            f.push_back(finding(L"system.firmware", Category::Configuration, Status::Info, L"Firmware (BIOS / UEFI)", title, why,
                                {{kFirmwareApi, mode.empty() ? L"not available" : mode}}));
        } else {
            f.push_back(unavailableFinding(L"system.firmware", Category::Configuration, L"Firmware (BIOS / UEFI)", L"The firmware mode and version",
                                           L"mode: " + raw.firmwareMode.error() + L"; version: " + machine.biosVersion.value.error()));
        }
    }

    // TPM
    if (raw.tpm) {
        if (raw.tpm->present) {
            const std::wstring version = tpmVersion ? *tpmVersion : std::wstring();
            f.push_back(finding(L"system.tpm", Category::Security, Status::Ok, L"Trusted Platform Module",
                                version.empty() ? L"A TPM is present" : L"TPM " + version + L" is present",
                                L"A TPM stores encryption keys in hardware; BitLocker and Windows 11 use it.", {{kTbs, L"TPM device found"}}, L"",
                                TagSet{Tag::Security}));
        } else {
            f.push_back(finding(L"system.tpm", Category::Security, Status::Info, L"Trusted Platform Module", L"No TPM is available to Windows",
                                L"Either the computer has no TPM or it is switched off in the firmware (often called fTPM, PTT or "
                                L"Security Device). Windows 11 and BitLocker's hardware protection need one.",
                                {{kTbs, L"TBS reports no TPM"}}, L"If the computer should have one, check the BIOS/UEFI security settings.",
                                TagSet{Tag::Security}));
        }
    } else {
        f.push_back(unavailableFinding(L"system.tpm", Category::Security, L"Trusted Platform Module", L"The TPM state", raw.tpm.error()));
    }

    // Processor
    {
        const std::wstring counts = describeCpuCounts(cpu);
        const std::wstring title = joinNonEmpty({textOr(cpu.name.value), counts}, L", ");
        if (!title.empty()) {
            std::wstring why = L"The processor as reported by Windows and the firmware.";
            if (cpu.hybridLayout) why += L" Hybrid design: " + *cpu.hybridLayout + L".";
            if (!cpu.name.value) why += L" Name unavailable: " + cpu.name.value.error() + L".";
            if (counts.empty()) why += L" Core and thread counts unavailable: " + cpu.cores.error() + L".";
            f.push_back(finding(L"system.cpu", Category::Processor, Status::Info, L"Processor", title, why,
                                {{cpu.name.value ? cpu.name.source : cpu.countsSource, title}}));
        } else {
            f.push_back(unavailableFinding(L"system.cpu", Category::Processor, L"Processor", L"The processor details",
                                           L"name: " + cpu.name.value.error() + L"; counts: " + cpu.cores.error()));
        }
    }

    // Memory
    {
        std::wstring title;
        if (mem.usableGiB) title = formatDecimal(*mem.usableGiB, 1) + L" GiB usable";
        else if (mem.installedGiB) title = formatDecimal(*mem.installedGiB, 1) + L" GiB installed";
        if (!title.empty()) {
            std::wstring detail = joinNonEmpty({textOr(mem.type), textOr(mem.speed)}, L" ");
            if (mem.slotsPopulated && mem.slotsTotal) detail = joinNonEmpty({detail, std::to_wstring(*mem.slotsPopulated) + L" of " + std::to_wstring(*mem.slotsTotal) + L" slots used"}, L", ");
            if (!detail.empty()) title += L" (" + detail + L")";
            std::wstring why = L"Physical memory as reported by Windows and the firmware.";
            if (mem.usableGiB && mem.installedGiB && *mem.installedGiB - *mem.usableGiB >= 1.0)
                why += L" Windows can use " + formatDecimal(*mem.usableGiB, 1) + L" of " + formatDecimal(*mem.installedGiB, 1) +
                       L" GiB installed; hardware (such as integrated graphics) reserves part of it, and a larger gap can also mean a module is not recognised.";
            if (!mem.usableGiB) why += L" Usable memory unavailable: " + mem.usableGiB.error() + L".";
            if (!mem.installedGiB) why += L" Installed memory unavailable: " + mem.installedGiB.error() + L".";
            f.push_back(finding(L"system.memory", Category::Memory, Status::Info, L"Memory", title, why,
                                {{mem.usableGiB ? kMemApi : smbiosMem, title}}));
        } else {
            f.push_back(unavailableFinding(L"system.memory", Category::Memory, L"Memory", L"The memory size",
                                           L"usable: " + mem.usableGiB.error() + L"; installed: " + mem.installedGiB.error()));
        }
    }
    return out;
}

}  // namespace pchc::overview
