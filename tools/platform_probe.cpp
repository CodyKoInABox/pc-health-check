// Developer/diagnostic console tool for the platform layer. Not part of the shipped app.
//
//   pchc_platform_probe                 overview: registry, SMBIOS, firmware, WMI samples
//   pchc_platform_probe --system       the system overview collector's components and findings
//   pchc_platform_probe --cpu          the processor collector's components and findings
//   pchc_platform_probe --memory       the memory collector's components and findings
//   pchc_platform_probe --smoke         self-checks with PASS/FAIL, exit code 0 when all pass
//   pchc_platform_probe --wmi "<WQL>"   run a WQL query and print every row
//   pchc_platform_probe --reg <HKLM|HKCU>\<key> [value]   read a registry key or value
//   pchc_platform_probe --storage       every disk and volume fact the storage collector reports
//   pchc_platform_probe --devices       present devices and drivers: one line each, details for those with findings
//   pchc_platform_probe --power         batteries and power settings as the collector reports them, with findings
//   pchc_platform_probe --events        stability events (90 days), crash dumps, as the collector sees them
//   pchc_platform_probe --os            pending restart, CBS.log results, update history, firewall, UAC, BitLocker
//   pchc_platform_probe --gpu           DXGI adapters, display devices, NVML, and the GPU components built
//   pchc_platform_probe --config        startup programs, displays, graphics settings, NVMe links and their findings
//   pchc_platform_probe --network       the network collector's components and findings (counters, DHCP/DNS, Wi-Fi, driver resets)
//   pchc_platform_probe --lifetime      uptime, power-on history (System log), device install dates, EDID, GPU on-time estimate
//   pchc_platform_probe --services      the services collector's components and findings (stopped automatic services, events)
//   pchc_platform_probe --active        short opt-in active tests (5 s CPU, 256 MB memory, 64 MB disk) and cancel latency
#include <windows.h>

#include <cstdio>
#include <string>

#include "collectors/devices_collector.h"
#include "core/active/active_report.h"
#include "platform/active_tests.h"
#include "collectors/power_collector.h"
#include "collectors/network_collector.h"
#include "collectors/lifetime_collector.h"
#include "collectors/services_collector.h"
#include "core/config/config_report.h"
#include "core/cpu/cpu_report.h"
#include "core/rules/devices.h"
#include "core/rules/rules.h"
#include "core/events/classify.h"
#include "core/format.h"
#include "core/gpu/gpu_report.h"
#include "core/memory/memory_report.h"
#include "core/os/cbs_log.h"
#include "core/os/decode.h"
#include "core/overview/labels.h"
#include "core/overview/system_overview.h"
#include "core/smbios.h"
#include "core/text.h"
#include "platform/com.h"
#include "platform/config_state.h"
#include "platform/cpu.h"
#include "platform/crash_dumps.h"
#include "platform/devices.h"
#include "platform/power.h"
#include "platform/display_devices.h"
#include "platform/memory.h"
#include "platform/dll.h"
#include "platform/dxgi_adapters.h"
#include "platform/eventlog.h"
#include "platform/firmware.h"
#include "platform/nvml.h"
#include "platform/os_state.h"
#include "platform/security_com.h"
#include "platform/elevation.h"
#include "platform/registry.h"
#include "platform/storage.h"
#include "platform/sysinfo.h"
#include "platform/win_error.h"
#include "platform/wmi.h"

using namespace pchc;
using namespace pchc::platform;

namespace {

void out(const std::wstring& line) {
    const std::string utf8 = wideToUtf8(line) + "\n";
    std::fwrite(utf8.data(), 1, utf8.size(), stdout);
}

std::wstring opt(const std::optional<std::wstring>& v) {
    if (!v) return L"(not provided)";
    return isOemPlaceholder(*v) ? *v + L"  [OEM placeholder]" : *v;
}

template <class T>
std::wstring num(const std::optional<T>& v, const wchar_t* unit = L"") {
    return v ? std::to_wstring(*v) + unit : L"(unknown)";
}

void printSmbios() {
    out(L"== SMBIOS");
    const auto table = readSmbios();
    if (!table) return out(L"  unavailable: " + table.error());
    out(L"  version " + std::to_wstring(table->majorVersion) + L"." + std::to_wstring(table->minorVersion) + L", " +
        std::to_wstring(table->structures.size()) + L" structures" +
        (table->truncated ? L"  TRUNCATED: " + table->parseNote : L""));
    for (const auto* s : table->ofType(0))
        if (const auto b = decodeBios(*s))
            out(L"  BIOS: " + opt(b->vendor) + L" / " + opt(b->version) + L" / " + opt(b->releaseDate));
    for (const auto* s : table->ofType(1))
        if (const auto b = decodeSystem(*s, *table)) out(L"  System: " + opt(b->manufacturer) + L" / " + opt(b->product));
    for (const auto* s : table->ofType(2))
        if (const auto b = decodeBaseboard(*s)) out(L"  Board: " + opt(b->manufacturer) + L" / " + opt(b->product));
    for (const auto* s : table->ofType(3))
        if (const auto b = decodeChassis(*s)) out(L"  Chassis: " + b->typeName);
    for (const auto& p : processors(*table))
        out(L"  CPU: " + opt(p.version) + L", cores " + num(p.cores) + L", threads " + num(p.threads) + L", max " + num(p.maxSpeedMHz, L" MHz"));
    for (const auto& a : memoryArrays(*table))
        out(L"  Memory array: " + std::to_wstring(a.deviceSlots.value_or(0)) + L" slots, ECC: " + a.errorCorrection);
    for (const auto& d : memoryDevices(*table)) {
        std::wstring size = d.sizeBytes ? std::to_wstring(*d.sizeBytes / (1024 * 1024)) + L" MB" : L"(unknown size)";
        out(L"  DIMM " + opt(d.deviceLocator) + L": " + (d.populated.value_or(true) ? size + L" " + d.memoryType + L" rated " + num(d.speedMTs, L" MT/s") + L", running " + num(d.configuredSpeedMTs, L" MT/s") + L", " + opt(d.partNumber) : L"empty"));
    }
}

void printRows(const WmiQueryResult& r) {
    int i = 0;
    for (const WmiRow& row : r.rows) {
        out(L"  [" + std::to_wstring(i++) + L"]");
        for (const auto& [name, value] : row.properties) {
            std::wstring text = formatValue(value);
            if (const auto* u = std::get_if<Unavailable>(&value)) text += L" (" + u->reason + L")";
            out(L"    " + name + L" = " + text);
        }
    }
    if (!r.warning.empty()) out(L"  warning: " + r.warning);
}

int runWmi(const std::wstring& wql) {
    ComApartment com;
    auto conn = WmiConnection::connect();
    if (!conn) return out(L"unavailable: " + conn.error()), 1;
    auto result = conn->query(wql);
    if (!result) return out(L"unavailable: " + result.error()), 1;
    out(std::to_wstring(result->rows.size()) + L" row(s)");
    printRows(result.value());
    return 0;
}

int runReg(const std::wstring& path, const std::wstring& valueName) {
    const std::size_t slash = path.find(L'\\');
    const std::wstring hiveText = path.substr(0, slash);
    const std::wstring sub = slash == std::wstring::npos ? L"" : path.substr(slash + 1);
    RegHive hive = RegHive::LocalMachine;
    if (equalsNoCase(hiveText, L"HKCU")) hive = RegHive::CurrentUser;
    else if (equalsNoCase(hiveText, L"HKCR")) hive = RegHive::ClassesRoot;
    else if (equalsNoCase(hiveText, L"HKU")) hive = RegHive::Users;
    else if (!equalsNoCase(hiveText, L"HKLM")) return out(L"unknown hive " + hiveText), 1;
    auto key = RegKey::open(hive, sub);
    if (!key) return out(L"unavailable: " + key.error()), 1;
    if (!valueName.empty()) {
        auto v = key->read(valueName);
        if (!v) return out(L"unavailable: " + v.error()), 1;
        return out(formatValue(v.value())), 0;
    }
    if (auto values = key->valueNames()) for (const auto& n : values.value()) out(L"value  " + (n.empty() ? L"(Default)" : n));
    if (auto keys = key->subKeyNames()) for (const auto& n : keys.value()) out(L"subkey " + n);
    return 0;
}

int runOverview() {
    out(L"== Registry");
    const wchar_t* cv = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    for (const wchar_t* name : {L"ProductName", L"DisplayVersion", L"CurrentBuildNumber", L"UBR"}) {
        const auto v = readRegistryValue(RegHive::LocalMachine, cv, name);
        out(std::wstring(L"  ") + name + L" = " + (v ? formatValue(v.value()) : L"unavailable: " + v.error()));
    }
    printSmbios();
    out(L"== Firmware");
    const auto type = firmwareType();
    out(L"  boot type: " + (type ? std::wstring(type.value() == FirmwareType::Uefi ? L"UEFI" : type.value() == FirmwareType::Bios ? L"Legacy BIOS" : L"unknown") : L"unavailable: " + type.error()));
    if (const auto acpi = enumFirmwareTables(kProviderAcpi)) {
        std::wstring names;
        for (DWORD id : acpi.value()) {
            for (int shift = 0; shift <= 24; shift += 8) names.push_back(static_cast<wchar_t>((id >> shift) & 0xFF));
            names.push_back(L' ');
        }
        out(L"  ACPI tables: " + names);
    } else {
        out(L"  ACPI tables unavailable: " + acpi.error());
    }
    out(L"== WMI");
    ComApartment com;
    if (auto conn = WmiConnection::connect()) {
        for (const wchar_t* q : {L"SELECT Caption, Version, LastBootUpTime, TotalVisibleMemorySize FROM Win32_OperatingSystem",
                                 L"SELECT Name, NumberOfCores, MaxClockSpeed FROM Win32_Processor"}) {
            out(std::wstring(L"  ") + q);
            if (auto r = conn->query(q)) printRows(r.value());
            else out(L"  unavailable: " + r.error());
        }
    } else {
        out(L"  unavailable: " + conn.error());
    }
    return 0;
}

// Components and findings exactly as the app would show them, with keys and sources.
void printBuilt(const std::vector<Component>& components, const std::vector<Finding>& findings) {
    for (const Component& c : components) {
        out(L"== " + c.name + L"  [" + c.id + L", " + std::wstring(toString(c.category)) + L"]");
        for (const Property& p : c.properties) {
            std::wstring text = formatValue(p.value);
            if (const auto* u = std::get_if<Unavailable>(&p.value)) text += L" (" + u->reason + L")";
            else if (!p.unit.empty()) text += L" " + p.unit;
            out(L"  " + std::wstring(::pchc::overview::propertyLabel(p.key)) + L" [" + p.key + L"] = " + text + L"   <- " + p.source);
        }
    }
    out(L"== Findings");
    for (const Finding& f : findings) {
        out(L"  " + std::wstring(toString(f.status)) + L"  " + f.subject + L": " + f.title);
        out(L"      " + f.explanation);
    }
}

// What the configuration collector produces on this machine, with the rule findings.
int runConfig() {
    ::pchc::config::ConfigInputs in;
    in.startup = readStartupRegistryAndFolders();
    {
        const ComApartment com;
        in.startup.push_back(readLogonTasks());
    }
    in.displays = readDisplays();
    in.graphics = readGraphicsSettings();
    in.nvme = listNvmeLinks();
    Report report;
    report.components = ::pchc::config::buildConfigComponents(in);
    printBuilt(report.components, ::pchc::rules::evaluateRules(report));
    return 0;
}

// What the system overview collector produces on this machine.
int runSystem() {
    const ::pchc::overview::SystemOverview built = ::pchc::overview::buildSystemOverview(gatherSystemRaw());
    printBuilt(built.components, built.findings);
    return 0;
}

// What the processor collector produces on this machine (samples the counters for ~2.5 s).
int runCpu() {
    ComApartment com;
    const ::pchc::cpu::CpuReport built = ::pchc::cpu::buildCpuReport(gatherCpuRaw({}, {}));
    printBuilt(built.components, built.findings);
    return 0;
}

// What the memory collector produces on this machine.
int runMemory() {
    ComApartment com;
    const ::pchc::memory::MemoryReport built = ::pchc::memory::buildMemoryReport(gatherMemoryRaw(nullptr));
    printBuilt(built.components, built.findings);
    return 0;
}

// ---- --smoke -------------------------------------------------------------------------

void printComponent(const Component& c) {
    out(L"");
    out(c.name + L"  [" + c.id + L"]");
    for (const Property& p : c.properties) {
        std::wstring v = formatValue(p.value);
        if (const auto* u = std::get_if<Unavailable>(&p.value)) v += L" (" + u->reason + L")";
        else if (!p.unit.empty()) v += L" " + p.unit;
        out(L"  " + p.key + L" = " + v + L"    <" + p.source + L">");
    }
}

int runStorage() {
    const bool elevated = isProcessElevated();
    out(elevated ? L"Running as administrator." : L"Running as a standard user (NVMe health usually needs administrator).");
    std::vector<storage::DiskSnapshot> disks;
    for (std::uint32_t n : listPhysicalDisks()) {
        disks.push_back(readDisk(n, elevated));
        printComponent(storage::diskComponent(disks.back()));
    }
    const auto volumes = readVolumes();
    for (const auto& v : volumes) printComponent(storage::volumeComponent(v));
    out(L"");
    out(storage::summarizeStorageRun(disks, volumes.size()).message);
    return 0;
}

int runDevices() {
    ::pchc::DevicesCollector collector;
    ::pchc::CollectorOutput result;
    collector.collect(::pchc::CollectContext{}, result);
    out(L"Outcome: " + std::wstring(toString(result.outcome)) + (result.message.empty() ? L"" : L" - " + result.message));
    Report report;
    report.components = result.components;
    std::vector<Finding> findings;
    rules::evaluateDevices(report, findings);
    for (const Component& c : report.components) {
        const auto prop = [&](std::wstring_view key) {
            for (const Property& p : c.properties)
                if (p.key == key) return formatValue(p.value);
            return std::wstring(L"-");
        };
        out(c.id + L"  " + prop(L"device.class") + L"  " + c.name + L"  code " + prop(L"device.problem_code") + L"  " +
            prop(L"driver.provider") + L" " + prop(L"driver.version") + L" " + prop(L"driver.date"));
    }
    out(L"");
    out(std::to_wstring(report.components.size()) + L" components, " + std::to_wstring(findings.size()) + L" finding(s)");
    for (const Finding& f : findings)
        out(std::wstring(toString(f.status)) + L"  " + f.ruleId + L"  " + f.subject + L": " + f.title);
    return 0;
}

int runPower() {
    ::pchc::PowerCollector collector;
    ::pchc::CollectorOutput result;
    collector.collect(::pchc::CollectContext{}, result);
    out(L"Outcome: " + std::wstring(toString(result.outcome)) + (result.message.empty() ? L"" : L" - " + result.message));
    Report report;
    report.components = result.components;
    for (const Component& c : report.components) printComponent(c);
    out(L"");
    for (const Finding& f : rules::evaluateRules(report))
        out(std::wstring(toString(f.status)) + L"  " + f.ruleId + L"  " + f.subject + L": " + f.title);
    return 0;
}

// What the services collector produces on this machine, with the rule findings.
int runServices() {
    const auto collector = ::pchc::createServicesCollector();
    ::pchc::CollectorOutput result;
    collector->collect(::pchc::CollectContext{}, result);
    out(L"Outcome: " + std::wstring(toString(result.outcome)) + (result.message.empty() ? L"" : L" - " + result.message));
    Report report;
    report.components = result.components;
    for (const Component& c : report.components) printComponent(c);
    out(L"");
    for (const Finding& f : rules::evaluateRules(report))
        out(std::wstring(toString(f.status)) + L"  " + f.ruleId + L"  " + f.subject + L": " + f.title);
    return 0;
}

// What the network collector produces on this machine, with the rule findings.
int runNetwork() {
    const auto collector = ::pchc::createNetworkCollector();
    ::pchc::CollectorOutput result;
    collector->collect(::pchc::CollectContext{}, result);
    out(L"Outcome: " + std::wstring(toString(result.outcome)) + (result.message.empty() ? L"" : L" - " + result.message));
    Report report;
    report.components = result.components;
    for (const Component& c : report.components) printComponent(c);
    out(L"");
    for (const Finding& f : rules::evaluateRules(report))
        out(std::wstring(toString(f.status)) + L"  " + f.ruleId + L"  " + f.subject + L": " + f.title);
    return 0;
}

// The lifetime collector as the app runs it: components, then the collector's own findings.
int runLifetime() {
    const auto collector = ::pchc::createLifetimeCollector();
    ::pchc::CollectorOutput result;
    collector->collect(::pchc::CollectContext{}, result);
    out(L"Outcome: " + std::wstring(toString(result.outcome)) + (result.message.empty() ? L"" : L" - " + result.message));
    for (const Component& c : result.components) printComponent(c);
    out(L"");
    for (const Finding& f : result.findings) out(std::wstring(toString(f.status)) + L"  " + f.ruleId + L"  " + f.subject + L": " + f.title);
    return 0;
}

// Short versions of the opt-in active tests, then how fast each one stops after a cancel.
int runActive() {
    ::pchc::platform::TestHooks hooks;
    hooks.log = [](const std::wstring& l) { out(L"  | " + l); };
    Report report;
    const auto cpuRun = ::pchc::platform::runCpuLoad(5, hooks);
    active::mergeIntoReport(report, active::cpuLoadComponent(cpuRun), active::cpuLoadRun(cpuRun));
    const auto memRun = ::pchc::platform::runMemoryTest(256 * active::kMiB, hooks);
    active::mergeIntoReport(report, active::memoryTestComponent(memRun), active::memoryTestRun(memRun));
    ::pchc::platform::DiskTestOptions disk;
    disk.fileBytes = 64 * active::kMiB;
    disk.rawVolume = true;
    const auto diskRun = ::pchc::platform::runDiskReadTest(disk, hooks);
    active::mergeIntoReport(report, active::diskReadComponent(diskRun), active::diskReadRun(diskRun));
    for (const Component& c : report.components) printComponent(c);
    out(L"");
    for (const Finding& f : rules::evaluateRules(report))
        out(std::wstring(toString(f.status)) + L"  " + f.ruleId + L"  " + f.subject + L": " + f.title);

    // Cancel latency: request a cancel 1.5 s into each test and time how long the runner takes to return.
    out(L"");
    const auto timeCancel = [](const wchar_t* name, auto&& runTest) {
        LARGE_INTEGER f, t0, t1, now;
        QueryPerformanceFrequency(&f);
        QueryPerformanceCounter(&t0);
        LARGE_INTEGER requested{};
        ::pchc::platform::TestHooks h;
        h.cancelled = [&] {
            QueryPerformanceCounter(&now);
            const bool late = (now.QuadPart - t0.QuadPart) * 1000 / f.QuadPart >= 1500;
            if (late && requested.QuadPart == 0) requested = now;
            return late;
        };
        runTest(h);
        QueryPerformanceCounter(&t1);
        const auto ms = requested.QuadPart ? (t1.QuadPart - requested.QuadPart) * 1000 / f.QuadPart : -1;
        out(std::wstring(name) + L": returned " + std::to_wstring(ms) + L" ms after the cancel request" + (ms >= 0 && ms <= 1000 ? L" (PASS)" : L" (FAIL)"));
        return ms >= 0 && ms <= 1000;
    };
    bool ok = true;
    ok &= timeCancel(L"CPU load", [](auto& h) { ::pchc::platform::runCpuLoad(60, h); });
    ok &= timeCancel(L"Memory test", [](auto& h) { ::pchc::platform::runMemoryTest(0, h); });
    ok &= timeCancel(L"Disk read", [](auto& h) {
        ::pchc::platform::DiskTestOptions o;
        o.fileBytes = 1024 * active::kMiB;
        ::pchc::platform::runDiskReadTest(o, h);
    });
    return ok ? 0 : 1;
}

int runEvents() {
    for (const events::EventQuery& q : events::eventQueries(90)) {
        const auto r = readEvents(q.channel, q.xpath);
        if (!r) {
            out(L"FAILED " + std::wstring(q.channel) + L": " + r.error());
            continue;
        }
        out(std::wstring(q.channel) + L": " + std::to_wstring(r->records.size()) + L" record(s)" +
            (r->capped ? L" (capped)" : L"") + (r->unparsed ? L", " + std::to_wstring(r->unparsed) + L" unparsed" : L""));
        for (const events::EventRecord& rec : r->records) {
            const auto e = events::classify(rec);
            if (!e) continue;
            out(L"  " + std::to_wstring(e->timeUnixMs) + L"  " + std::wstring(events::toString(e->signal)) + L"  " +
                e->provider + L"/" + std::to_wstring(e->eventId) + L"  " + e->summary +
                (e->detail.empty() ? L"" : L" (" + e->detail + L")"));
        }
    }
    const DumpLocations where = dumpLocations();
    for (const events::DumpScan& d : {scanDumpFolder(where.minidumpDir), scanDumpFile(where.memoryDump)}) {
        out(d.location + L": " + (d.error ? L"FAILED " + *d.error : std::to_wstring(d.files.size()) + L" file(s)"));
        for (const events::DumpFile& f : d.files)
            out(L"  " + f.path + L"  " + std::to_wstring(f.sizeBytes) + L" bytes  " +
                (f.bugcheckCode ? hex(*f.bugcheckCode, 8) : f.headerNote));
    }
    return 0;
}

int runGpu() {
    gpu::GpuInputs in;
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    in.nowMs = static_cast<std::int64_t>(((std::uint64_t{ft.dwHighDateTime} << 32 | ft.dwLowDateTime) - 116444736000000000ull) / 10000);
    in.adapters = listDxgiAdapters();
    if (!in.adapters) out(L"DXGI FAILED: " + in.adapters.error());
    else
        for (const gpu::DxgiAdapter& a : *in.adapters)
            out(L"DXGI: " + a.description + L"  " + hex(a.vendorId, 4) + L":" + hex(a.deviceId, 4) +
                (a.software ? L"  (software)" : L"") + L"  dedicated " + std::to_wstring(a.dedicatedVideoBytes) + L" B");
    in.devices = listDisplayDevices();
    if (!in.devices) out(L"SetupAPI FAILED: " + in.devices.error());
    else
        for (const gpu::DisplayDevice& d : *in.devices) out(L"Display device: " + d.description + L"  " + d.hardwareId);
    auto nv = readNvidiaGpus();
    out(nv ? (nv->error ? L"NVML: started with error: " + *nv->error : L"NVML: " + std::to_wstring(nv->devices.size()) + L" device(s)")
           : L"NVML: " + nv.error());
    in.nvml = std::move(nv);
    for (const Component& c : gpu::buildGpuComponents(in)) printComponent(c);
    return 0;
}

std::wstring yesNo(const Result<bool>& r) { return r ? (*r ? L"yes" : L"no") : L"FAILED " + r.error(); }

int runOs() {
    const auto restart = readPendingRestart();
    out(L"Restart pending: servicing " + yesNo(restart.servicing) + L", Windows Update " + yesNo(restart.windowsUpdate) +
        L", file renames " + yesNo(restart.fileRenames) + L", computer rename " + yesNo(restart.computerRename));
    const auto start = readServiceStartType(L"wuauserv");
    out(L"wuauserv Start: " + (start ? std::to_wstring(*start) : start.error()));
    if (const auto uac = readUacValues()) {
        out(L"UAC: " + os::decodeUac(uac->enableLua, uac->consentPromptAdmin, uac->promptOnSecureDesktop).description);
    } else {
        out(L"UAC FAILED: " + uac.error());
    }
    const auto log = readCbsLogTail(16u << 20);
    if (!log) out(L"CBS.log FAILED: " + log.error());
    else {
        const auto s = os::parseCbsLog(*log);
        out(L"CBS.log: " + std::to_wstring(log->size()) + L" chars");
        if (s.lastSfc)
            out(L"  last sfc " + s.lastSfc->started + L" .. " + s.lastSfc->ended + L", repaired " + std::to_wstring(s.lastSfc->repaired) +
                L", not repaired " + std::to_wstring(s.lastSfc->unrepaired) + (s.lastSfc->completed ? L", completed" : L", not completed"));
        if (s.lastDism)
            out(L"  last DISM " + s.lastDism->time + L" " + s.lastDism->operation + L": detected " + std::to_wstring(s.lastDism->detected) +
                L", repaired " + std::to_wstring(s.lastDism->repaired));
    }
    const ComApartment com;
    const auto history = readUpdateHistory(500);
    if (!history) out(L"Update history FAILED: " + history.error());
    else {
        out(L"Update history: " + std::to_wstring(history->size()) + L" entries");
        for (std::size_t k = 0; k < history->size() && k < 5; ++k)
            out(L"  " + formatUtc((*history)[k].dateMs) + L"  result " + std::to_wstring((*history)[k].resultCode) + L"  " + (*history)[k].title);
    }
    const auto fw = readFirewallProfiles();
    out(L"Firewall: domain " + yesNo(fw.domain) + L", private " + yesNo(fw.privateNetwork) + L", public " + yesNo(fw.publicNetwork));
    const auto bl = readBitLockerFromShell();
    if (!bl) out(L"BitLocker (shell) FAILED: " + bl.error());
    else
        for (const auto& v : *bl) out(L"BitLocker " + v.drive + (v.systemDrive ? L" (Windows)" : L"") + L": " + (v.status ? *v.status : v.status.error()));
    for (const auto& t : {measureFolder(L"user", userTempFolder(), 200000, 1500), measureFolder(L"windows", windowsTempFolder(), 200000, 1500)})
        out(L"Temp " + t.label + L" " + t.path + L": " + (t.bytes ? std::to_wstring(*t.bytes) + L" bytes in " + std::to_wstring(t.files) + L" files" + (t.capped ? L" (capped)" : L"") : t.bytes.error()));
    return 0;
}

int failures = 0;
void check(bool ok, const std::wstring& what, const std::wstring& detail = L"") {
    out(std::wstring(ok ? L"PASS  " : L"FAIL  ") + what + (detail.empty() ? L"" : L"  -- " + detail));
    if (!ok) ++failures;
}

int smoke() {
    // Registry: a value every Windows install has.
    const auto build = readRegistryString(RegHive::LocalMachine, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuildNumber");
    check(build.ok() && !build.value().empty(), L"registry: read CurrentBuildNumber", build ? build.value() : build.error());
    const auto missing = readRegistryValue(RegHive::LocalMachine, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"NoSuchValue_pchc");
    check(!missing.ok() && missing.error().find(L"does not exist") != std::wstring::npos, L"registry: missing value gives a reason", missing.error());
    const auto badKey = RegKey::open(RegHive::LocalMachine, L"SOFTWARE\\NoSuchKey_pchc");
    check(!badKey.ok(), L"registry: missing key gives a reason", badKey.error());
    if (const auto key = RegKey::open(RegHive::LocalMachine, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion")) {
        const auto names = key->valueNames();
        check(names.ok() && !names.value().empty(), L"registry: enumerate values");
        const auto wrongType = key->readInteger(L"CurrentBuildNumber");
        check(!wrongType.ok(), L"registry: wrong-type read is rejected", wrongType.error());
    }

    // Error formatting.
    const std::wstring msg = win32ErrorMessage(ERROR_FILE_NOT_FOUND);
    check(msg.find(L"(0x2)") != std::wstring::npos, L"errors: Win32 message carries the code", msg);
    check(hresultMessage(static_cast<HRESULT>(0x80041003)).find(L"Access denied") == 0, L"errors: WBEM access denied text");

    // DLL loader.
    auto kernel = DynamicLibrary::loadSystem(L"kernel32.dll");
    check(kernel.ok() && kernel.value().proc<void*>("GetTickCount64") != nullptr, L"dll: load kernel32 and resolve an export");
    check(!DynamicLibrary::loadSystem(L"C:\\Windows\\System32\\kernel32.dll").ok(), L"dll: paths are rejected");
    check(!DynamicLibrary::loadSystem(L"pchc_no_such_library.dll").ok(), L"dll: missing library gives a reason");

    // Firmware / SMBIOS: availability varies (VMs, ARM, Wine), so only check consistency.
    const auto smbios = readSmbios();
    if (smbios) {
        check(!smbios->structures.empty(), L"smbios: parsed structures", std::to_wstring(smbios->structures.size()) + L" structures, v" + std::to_wstring(smbios->majorVersion) + L"." + std::to_wstring(smbios->minorVersion) + (smbios->truncated ? L" (truncated: " + smbios->parseNote + L")" : L""));
    } else {
        out(L"INFO  smbios: not available here: " + smbios.error());
    }
    const auto fw = firmwareType();
    out(L"INFO  firmware type: " + (fw ? std::to_wstring(static_cast<int>(fw.value())) : fw.error()));

    // Devices: every Windows has some present devices; names and drivers vary (Wine exposes few).
    const auto present = enumeratePresentDevices();
    check(present.ok() && !present->empty(), L"devices: SetupAPI lists present devices",
          present ? std::to_wstring(present->size()) + L" devices" : present.error());
    if (present) {
        bool allHaveIds = true;
        for (const PresentDevice& d : *present) allHaveIds = allHaveIds && !d.snapshot.instanceId.empty();
        check(allHaveIds, L"devices: every device has an instance id");
    }
    check(readSpeedSetting(L"").maxSpeedMbps.error().find(L"does not list") != std::wstring::npos,
          L"devices: no driver key means no speed list, with a reason");

    // Power: a desktop (or Wine) has no battery, a laptop has at least one; either way the answer is
    // a list or a reason, and the settings parts report themselves.
    const auto batteries = readBatteries();
    check(batteries.ok(), L"power: battery list is read",
          batteries ? std::to_wstring(batteries->size()) + L" battery(ies)" : batteries.error());
    if (batteries)
        for (const power::BatteryReading& b : *batteries)
            check(b.information.ok() || !b.information.error().empty(), L"power: a battery that cannot be read says why");
    const power::PowerSettingsSnapshot settings = readPowerSettings();
    const Component powerComponent = power::powerSettingsComponent(settings);
    bool powerReasonsOk = !powerComponent.properties.empty();
    for (const Property& p : powerComponent.properties)
        if (const auto* u = std::get_if<Unavailable>(&p.value)) powerReasonsOk = powerReasonsOk && !u->reason.empty();
    check(powerReasonsOk, L"power: every unreadable setting has a reason");
    out(L"INFO  power: Fast Startup " + formatValue(powerComponent.properties[4].value) + L", processor max on AC " +
        formatValue(powerComponent.properties[1].value));

    // WMI.
    ComApartment com;
    check(com.ok(), L"com: apartment initialized", hex(static_cast<std::uint32_t>(com.result()), 8));
    auto conn = WmiConnection::connect();
    check(conn.ok(), L"wmi: connect ROOT\\CIMV2", conn.error());
    if (conn) {
        const auto os = conn->query(L"SELECT Caption, Version, TotalVisibleMemorySize FROM Win32_OperatingSystem");
        check(os.ok() && os->rows.size() == 1 && os->rows[0].find(L"Caption") != nullptr, L"wmi: Win32_OperatingSystem returns one row", os.ok() ? L"" : os.error());
        if (os && !os->rows.empty()) {
            const Value* caption = os->rows[0].find(L"caption");
            check(caption && std::holds_alternative<std::wstring>(*caption), L"wmi: string property and case-insensitive lookup", caption ? formatValue(*caption) : L"missing");
            const Value* mem = os->rows[0].find(L"TotalVisibleMemorySize");
            check(mem && std::holds_alternative<std::int64_t>(*mem) && std::get<std::int64_t>(*mem) > 0, L"wmi: numeric property (uint64 as number)", mem ? formatValue(*mem) : L"missing");
        }
        const auto bad = conn->query(L"SELECT * FROM Win32_ThisClassDoesNotExist_pchc");
        // Windows reports WBEM_E_INVALID_CLASS; Wine answers with an empty result. Either way no rows.
        check(!bad.ok() || bad->rows.empty(), L"wmi: unknown class yields no rows", bad.error());
        const auto badQuery = conn->query(L"THIS IS NOT WQL");
        check(!badQuery.ok(), L"wmi: invalid query gives a reason", badQuery.error());
    }
    const auto badNs = WmiConnection::connect(L"ROOT\\pchc_no_such_namespace");
    check(!badNs.ok(), L"wmi: unknown namespace gives a reason", badNs.error());

    // System overview: whatever the machine hides, every piece must come back with data or a reason.
    const ::pchc::overview::SystemOverview sys = ::pchc::overview::buildSystemOverview(gatherSystemRaw());
    check(sys.components.size() == 6 && sys.findings.size() == 7, L"overview: 6 components and 7 findings",
          std::to_wstring(sys.components.size()) + L" components, " + std::to_wstring(sys.findings.size()) + L" findings");
    auto fact = [&](std::wstring_view key) -> const Property* {
        for (const Component& c : sys.components)
            for (const Property& p : c.properties)
                if (p.key == key) return &p;
        return nullptr;
    };
    auto available = [&](std::wstring_view key) {
        const Property* p = fact(key);
        return p != nullptr && isAvailable(p->value);
    };
    const Property* buildProp = fact(L"os.build");
    check(available(L"os.build"), L"overview: OS build is read", buildProp ? formatValue(buildProp->value) : L"missing");
    check(available(L"os.uptime") && available(L"os.last_boot"), L"overview: uptime and last boot");
    check(available(L"computer.name"), L"overview: computer name");
    check(available(L"cpu.threads"), L"overview: logical processor count");
    check(available(L"memory.usable_gib"), L"overview: usable memory");
    bool reasonsOk = true;
    for (const Component& c : sys.components)
        for (const Property& p : c.properties)
            if (p.source.empty() || (std::holds_alternative<Unavailable>(p.value) && std::get<Unavailable>(p.value).reason.empty())) reasonsOk = false;
    check(reasonsOk, L"overview: every property has a source and every unavailable one a reason");
    for (std::wstring_view key : {L"computer.model", L"bios.version", L"bios.age_years", L"firmware.mode", L"security.secure_boot", L"security.tpm_present", L"cpu.name", L"memory.installed_gib"}) {
        const Property* p = fact(key);
        out(L"INFO  " + std::wstring(key) + L": " + (p ? formatValue(p->value) + (std::holds_alternative<Unavailable>(p->value) ? L" (" + std::get<Unavailable>(p->value).reason + L")" : L"") : L"missing"));
    }

    // Storage: every Windows system has a fixed volume; disks depend on the machine (VMs
    // expose virtual disks), so only their consistency is checked.
    const auto volumes = readVolumes();
    check(!volumes.empty(), L"storage: at least one fixed volume", std::to_wstring(volumes.size()) + L" volume(s)");
    for (const auto& v : volumes) {
        check(v.totalBytes.ok() && v.freeBytes.ok() && *v.freeBytes <= *v.totalBytes,
              L"storage: free space of " + (v.mountPoints.empty() ? v.volumeName : v.mountPoints.front()),
              v.totalBytes.ok() ? std::to_wstring(*v.freeBytes) + L" of " + std::to_wstring(*v.totalBytes) + L" bytes free"
                                : v.totalBytes.error());
    }
    for (std::uint32_t n : listPhysicalDisks()) {
        const auto d = readDisk(n, isProcessElevated());
        check(d.descriptor.ok(), L"storage: descriptor of PhysicalDrive" + std::to_wstring(n),
              d.descriptor.ok() ? storage::busTypeName(d.descriptor->busType) : d.descriptor.error());
        if (d.nvmeHealth)
            out(L"INFO  storage: NVMe health of PhysicalDrive" + std::to_wstring(n) + L": " +
                (d.nvmeHealth->ok() ? std::wstring(L"read") : d.nvmeHealth->error()));
        if (d.ata)
            out(L"INFO  storage: ATA SMART of PhysicalDrive" + std::to_wstring(n) + L": " +
                (d.ata->data.ok() ? L"read via " + d.ata->transport : d.ata->data.error()));
    }

    // Processor: identity and topology come from instructions/APIs every x86 Windows has.
    {
        const auto raw = gatherCpuRaw({2, 250}, {});  // COM is already initialised above.
        const auto id = raw.cpuid ? ::pchc::cpu::decodeCpuid(*raw.cpuid) : std::nullopt;
        check(id && !id->vendor.empty(), L"cpu: CPUID vendor", id ? id->vendor : std::wstring(L"no CPUID data"));
        const DWORD active = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        check(raw.topology && raw.topology->logical == active && raw.topology->cores > 0, L"cpu: topology matches the active processor count",
              raw.topology ? std::to_wstring(raw.topology->cores) + L" cores, " + std::to_wstring(raw.topology->logical) + L" threads, " +
                                 std::to_wstring(active) + L" active"
                           : raw.topology.error());
        const ::pchc::cpu::CpuReport built = ::pchc::cpu::buildCpuReport(raw);
        bool cpuReasonsOk = !built.components.empty();
        for (const Component& c : built.components)
            for (const Property& p : c.properties) {
                const auto* u = std::get_if<Unavailable>(&p.value);
                if (p.source.empty() || (u && u->reason.empty())) cpuReasonsOk = false;
            }
        check(cpuReasonsOk, L"cpu: every property has a source and every unavailable one a reason");
        out(L"INFO  cpu: performance counters: " + (raw.perf ? std::to_wstring(raw.perf->size()) + L" sample(s)" : raw.perf.error()));
        out(L"INFO  cpu: ACPI zones: " + (raw.acpiZones ? std::to_wstring(raw.acpiZones->size()) : raw.acpiZones.error()));
    }
    // Event log: a query on the System log works for any user; an unknown log fails with a reason.
    // Wine's event log is a stub that fails without an error code; that is not a bug in our code.
    const auto kp = readEvents(L"System", events::eventQueries(90)[1].xpath);
    if (!kp.ok() && kp.error().find(L"no error code") != std::wstring::npos)
        out(L"INFO  eventlog: this system's event log returns nothing and no error (Wine stub?): " + kp.error());
    else
        check(kp.ok(), L"eventlog: query the System log", kp ? std::to_wstring(kp->records.size()) + L" Kernel-Power 41 record(s)" : kp.error());
    const auto noLog = readEvents(L"pchc-no-such-log", L"*");
    check(!noLog.ok(), L"eventlog: unknown log gives a reason", noLog.error());
    // A stale error from an unrelated earlier call must never be reported as the reason.
    SetLastError(ERROR_INSUFFICIENT_BUFFER);
    const auto staleLog = readEvents(L"pchc-no-such-log", L"*");
    check(!staleLog.ok() && staleLog.error().find(L"Insufficient buffer") == std::wstring::npos,
          L"eventlog: a stale last-error is not reported as the reason", staleLog.error());

    // Graphics: DXGI always lists at least the Basic Render Driver; SetupAPI lists display devices.
    const auto adapters = listDxgiAdapters();
    check(adapters.ok() && !adapters->empty(), L"gpu: DXGI lists adapters",
          adapters ? std::to_wstring(adapters->size()) + L" adapter(s)" : adapters.error());
    const auto displays = listDisplayDevices();
    check(displays.ok(), L"gpu: SetupAPI lists display devices",
          displays ? std::to_wstring(displays->size()) + L" device(s)" : displays.error());
    const auto escape = DynamicLibrary::loadFromProgramFiles(L"..\\Windows\\System32\\kernel32.dll");
    check(!escape.ok(), L"dll: Program Files loader refuses to climb out", escape.ok() ? L"" : escape.error());
    const auto nv = readNvidiaGpus();
    out(L"INFO  gpu: NVML " + (nv ? (nv->error ? *nv->error : std::to_wstring(nv->devices.size()) + L" device(s)") : nv.error()));

    // Memory: commit figures exist on every Windows; SMBIOS and the event log may not (VMs, Wine).
    {
        const auto raw = gatherMemoryRaw(nullptr);  // COM is already initialised above.
        check(raw.performance && raw.performance->commitLimitBytes >= raw.performance->commitTotalBytes &&
                  raw.performance->physicalTotalBytes > 0,
              L"memory: commit charge within the commit limit",
              raw.performance ? std::to_wstring(raw.performance->commitTotalBytes >> 20) + L" of " +
                                    std::to_wstring(raw.performance->commitLimitBytes >> 20) + L" MiB"
                              : raw.performance.error());
        const ::pchc::memory::MemoryReport built = ::pchc::memory::buildMemoryReport(raw);
        bool memReasonsOk = !built.components.empty();
        for (const Component& c : built.components)
            for (const Property& p : c.properties) {
                const auto* u = std::get_if<Unavailable>(&p.value);
                if (p.source.empty() || (u && u->reason.empty())) memReasonsOk = false;
            }
        check(memReasonsOk, L"memory: every property has a source and every unavailable one a reason");
        out(L"INFO  memory: modules: " + (raw.smbios ? std::to_wstring(raw.smbios->devices.size()) + L" SMBIOS device(s)" : raw.smbios.error()));
        out(L"INFO  memory: test results: " + (raw.diagnosticEvents ? std::to_wstring(raw.diagnosticEvents->size()) + L" event(s)" : raw.diagnosticEvents.error()));
    }

    // Configuration reads: the registry/folder sources must be readable; displays and logon tasks
    // depend on the session (a CI runner may have neither), so they are information.
    bool startupOk = true;
    std::wstring startupWhy;
    for (const auto& src : readStartupRegistryAndFolders())
        if (!src.entries) startupOk = false, startupWhy += src.label + L": " + src.entries.error() + L"; ";
    check(startupOk, L"config: Run keys and Startup folders are readable", startupWhy);
    const auto nvmeLinks = listNvmeLinks();
    check(nvmeLinks.ok(), L"config: SetupAPI lists storage controllers", nvmeLinks ? std::to_wstring(nvmeLinks->size()) + L" NVMe controller(s)" : nvmeLinks.error());
    const auto shownDisplays = readDisplays();
    out(L"INFO  config: displays " + (shownDisplays ? std::to_wstring(shownDisplays->size()) : shownDisplays.error()));
    const auto tasks = readLogonTasks();  // COM is initialized above.
    out(L"INFO  config: logon tasks " + (tasks.entries ? std::to_wstring(tasks.entries->size()) : tasks.entries.error()));

    // Windows servicing and security: every read is a plain read; errors must carry a reason.
    const auto restart = readPendingRestart();
    check(restart.servicing.ok() && restart.windowsUpdate.ok(), L"os: pending-restart markers readable",
          restart.servicing ? restart.windowsUpdate.error() : restart.servicing.error());
    const auto uacValues = readUacValues();
    check(uacValues.ok(), L"os: UAC policy key readable", uacValues.ok() ? L"" : uacValues.error());
    const auto wuStart = readServiceStartType(L"wuauserv");
    check(wuStart.ok(), L"os: wuauserv start type", wuStart ? std::to_wstring(*wuStart) : wuStart.error());
    const auto temp = measureFolder(L"user", userTempFolder(), 200000, 1500);
    check(temp.bytes.ok(), L"os: user temp folder measured", temp.bytes ? std::to_wstring(temp.files) + L" file(s)" : temp.bytes.error());
    const auto cbsLog = readCbsLogTail(1u << 20);
    out(L"INFO  os: CBS.log " + (cbsLog ? std::to_wstring(cbsLog->size()) + L" chars read" : cbsLog.error()));
    {
        const ComApartment osCom;
        const auto profiles = readFirewallProfiles();
        out(L"INFO  os: firewall public profile " + yesNo(profiles.publicNetwork));
        const auto history = readUpdateHistory(50);
        out(L"INFO  os: update history " + (history ? std::to_wstring(history->size()) + L" entries" : history.error()));
    }

    out(failures == 0 ? L"ALL CHECKS PASSED" : std::to_wstring(failures) + L" CHECK(S) FAILED");
    return failures == 0 ? 0 : 1;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (argc >= 2 && std::wstring(argv[1]) == L"--smoke") return smoke();
    if (argc >= 2 && std::wstring(argv[1]) == L"--system") return runSystem();
    if (argc >= 2 && std::wstring(argv[1]) == L"--cpu") return runCpu();
    if (argc >= 2 && std::wstring(argv[1]) == L"--memory") return runMemory();
    if (argc >= 3 && std::wstring(argv[1]) == L"--wmi") return runWmi(argv[2]);
    if (argc >= 2 && std::wstring(argv[1]) == L"--storage") return runStorage();
    if (argc >= 2 && std::wstring(argv[1]) == L"--devices") return runDevices();
    if (argc >= 2 && std::wstring(argv[1]) == L"--power") return runPower();
    if (argc >= 2 && std::wstring(argv[1]) == L"--events") return runEvents();
    if (argc >= 2 && std::wstring(argv[1]) == L"--gpu") return runGpu();
    if (argc >= 2 && std::wstring(argv[1]) == L"--os") return runOs();
    if (argc >= 2 && std::wstring(argv[1]) == L"--config") return runConfig();
    if (argc >= 2 && std::wstring(argv[1]) == L"--active") return runActive();
    if (argc >= 2 && std::wstring(argv[1]) == L"--services") return runServices();
    if (argc >= 2 && std::wstring(argv[1]) == L"--network") return runNetwork();
    if (argc >= 2 && std::wstring(argv[1]) == L"--lifetime") return runLifetime();
    if (argc >= 3 && std::wstring(argv[1]) == L"--reg") return runReg(argv[2], argc >= 4 ? argv[3] : L"");
    if (argc >= 2) {
        out(L"usage: pchc_platform_probe [--smoke | --system | --cpu | --memory | --storage | --os | --devices | --power | --events | --gpu | --config | --services | --network | --lifetime | --active | --wmi \"<WQL>\" | --reg <hive\\key> [value]]");
        return 2;
    }
    return runOverview();
}
