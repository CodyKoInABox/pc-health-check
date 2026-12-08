#include "core/events/classify.h"

#include <array>
#include <utility>

#include "core/text.h"

namespace pchc::events {
namespace {

constexpr std::array<std::pair<std::uint32_t, std::wstring_view>, 40> kBugchecks{{
    {0x0A, L"IRQL_NOT_LESS_OR_EQUAL"},
    {0x18, L"REFERENCE_BY_POINTER"},
    {0x19, L"BAD_POOL_HEADER"},
    {0x1A, L"MEMORY_MANAGEMENT"},
    {0x1E, L"KMODE_EXCEPTION_NOT_HANDLED"},
    {0x24, L"NTFS_FILE_SYSTEM"},
    {0x3B, L"SYSTEM_SERVICE_EXCEPTION"},
    {0x4E, L"PFN_LIST_CORRUPT"},
    {0x50, L"PAGE_FAULT_IN_NONPAGED_AREA"},
    {0x77, L"KERNEL_STACK_INPAGE_ERROR"},
    {0x7A, L"KERNEL_DATA_INPAGE_ERROR"},
    {0x7B, L"INACCESSIBLE_BOOT_DEVICE"},
    {0x7E, L"SYSTEM_THREAD_EXCEPTION_NOT_HANDLED"},
    {0x7F, L"UNEXPECTED_KERNEL_MODE_TRAP"},
    {0x9C, L"MACHINE_CHECK_EXCEPTION"},
    {0x9F, L"DRIVER_POWER_STATE_FAILURE"},
    {0xA0, L"INTERNAL_POWER_ERROR"},
    {0xBE, L"ATTEMPTED_WRITE_TO_READONLY_MEMORY"},
    {0xC2, L"BAD_POOL_CALLER"},
    {0xC4, L"DRIVER_VERIFIER_DETECTED_VIOLATION"},
    {0xC5, L"DRIVER_CORRUPTED_EXPOOL"},
    {0xD1, L"DRIVER_IRQL_NOT_LESS_OR_EQUAL"},
    {0xEA, L"THREAD_STUCK_IN_DEVICE_DRIVER"},
    {0xEF, L"CRITICAL_PROCESS_DIED"},
    {0xF4, L"CRITICAL_OBJECT_TERMINATION"},
    {0xFC, L"ATTEMPTED_EXECUTE_OF_NOEXECUTE_MEMORY"},
    {0x101, L"CLOCK_WATCHDOG_TIMEOUT"},
    {0x109, L"CRITICAL_STRUCTURE_CORRUPTION"},
    {0x10E, L"VIDEO_MEMORY_MANAGEMENT_INTERNAL"},
    {0x113, L"VIDEO_DXGKRNL_FATAL_ERROR"},
    {0x116, L"VIDEO_TDR_FAILURE"},
    {0x117, L"VIDEO_TDR_TIMEOUT_DETECTED"},
    {0x119, L"VIDEO_SCHEDULER_INTERNAL_ERROR"},
    {0x124, L"WHEA_UNCORRECTABLE_ERROR"},
    {0x133, L"DPC_WATCHDOG_VIOLATION"},
    {0x139, L"KERNEL_SECURITY_CHECK_FAILURE"},
    {0x13A, L"KERNEL_MODE_HEAP_CORRUPTION"},
    {0x154, L"UNEXPECTED_STORE_EXCEPTION"},
    {0x1CA, L"SYNTHETIC_WATCHDOG_TIMEOUT"},
    {0xC000021A, L"STATUS_SYSTEM_PROCESS_TERMINATED"},
}};

// WHEA_ERROR_SOURCE_TYPE (wheadef / ntddk), as written in the ErrorSource event field.
constexpr std::array<std::wstring_view, 19> kWheaSources{
    L"Machine Check Exception", L"Corrected Machine Check", L"Corrected Platform Error",
    L"Non-Maskable Interrupt", L"PCI Express", L"Generic", L"INIT", L"Boot", L"SCI Generic",
    L"Itanium MCA", L"Itanium CMC", L"Itanium CPE", L"Generic V2", L"SCI Generic V2", L"BMC",
    L"Persistent Memory", L"Device Driver", L"Synchronous External Abort", L"SError Interrupt"};

constexpr std::array<std::wstring_view, 10> kStorageProviders{
    L"disk", L"storahci", L"stornvme", L"storport", L"iaStorA", L"iaStorAC", L"iaStorAVC", L"iaStorV",
    L"nvstor", L"amdsata"};

bool isStorageProvider(std::wstring_view p) {
    for (std::wstring_view s : kStorageProviders)
        if (equalsNoCase(p, s)) return true;
    return false;
}

bool atLeastWarning(Level l) { return l == Level::Critical || l == Level::Error || l == Level::Warning; }

std::wstring firstLine(std::wstring_view s) {
    s = trim(s);
    const std::size_t nl = s.find_first_of(L"\r\n");
    std::wstring line(trim(s.substr(0, nl)));
    constexpr std::size_t kMax = 240;
    if (line.size() > kMax) line = line.substr(0, kMax - 3) + L"...";
    return line;
}

std::wstring firstData(const EventRecord& r, std::initializer_list<std::wstring_view> names) {
    for (std::wstring_view n : names)
        if (const std::wstring* v = r.get(n); v && !trim(*v).empty()) return std::wstring(trim(*v));
    return {};
}

// What Kernel-Power 41 itself records about the moment power went: a held power button
// (LongPowerButtonPressDetected, Windows 10 2004 and later), a power button press shortly before
// (PowerButtonTimestamp), or a sleep transition in progress (SleepInProgress). Empty when none.
std::wstring kernelPower41Detail(const EventRecord& r) {
    std::vector<std::wstring> parts;
    const std::wstring held = firstData(r, {L"LongPowerButtonPressDetected"});
    const std::wstring pressed = firstData(r, {L"PowerButtonTimestamp"});
    if (equalsNoCase(held, L"true")) parts.push_back(L"the power button was held down to force it off");
    else if (!pressed.empty() && pressed != L"0") parts.push_back(L"the power button was pressed just before");
    const std::wstring sleep = firstData(r, {L"SleepInProgress"});
    if (!sleep.empty() && sleep != L"0" && !equalsNoCase(sleep, L"false"))
        parts.push_back(L"it happened while going to sleep or waking up");
    if (parts.empty()) return {};
    std::wstring s = join(parts, L"; ");
    s[0] = static_cast<wchar_t>(s[0] - L'a' + L'A');
    return s;
}

// "0x0000009f (0x00000003, ...)" -> 0x9F; also bare hex or decimal.
std::optional<std::uint32_t> parseCode(std::wstring_view s) {
    s = trim(s);
    const bool hexForm = s.size() > 2 && s[0] == L'0' && (s[1] == L'x' || s[1] == L'X');
    if (hexForm) s.remove_prefix(2);
    std::size_t n = 0;
    std::uint64_t v = 0;
    while (n < s.size() && n < 16) {
        const wchar_t c = s[n];
        unsigned d;
        if (c >= L'0' && c <= L'9') d = static_cast<unsigned>(c - L'0');
        else if (hexForm && c >= L'a' && c <= L'f') d = static_cast<unsigned>(c - L'a' + 10);
        else if (hexForm && c >= L'A' && c <= L'F') d = static_cast<unsigned>(c - L'A' + 10);
        else break;
        v = v * (hexForm ? 16u : 10u) + d;
        ++n;
    }
    if (n == 0 || v > 0xFFFFFFFFull) return std::nullopt;
    return static_cast<std::uint32_t>(v);
}

std::wstring diskSummary(std::uint32_t id) {
    switch (id) {
        case 7: return L"Disk reported a bad block";
        case 11: return L"Storage driver detected a controller error";
        case 51: return L"Error during a paging operation";
        case 129: return L"Storage driver reset the device (it stopped responding)";
        case 153: return L"Disk I/O operation was retried";
        default: return L"Storage error";
    }
}

}  // namespace

std::wstring_view toString(Signal s) {
    switch (s) {
        case Signal::WheaFatal: return L"Hardware error (fatal)";
        case Signal::WheaCorrected: return L"Hardware error (corrected)";
        case Signal::BugCheck: return L"Bug check";
        case Signal::UnexpectedShutdown: return L"Unexpected shutdown";
        case Signal::DiskError: return L"Disk error";
        case Signal::FsCorruption: return L"File system";
        case Signal::GpuReset: return L"GPU reset";
        case Signal::AppCrash: return L"App crash";
        case Signal::AppHang: return L"App hang";
    }
    return L"?";
}

std::uint32_t normalizeBugcheck(std::uint32_t code) {
    return (code & 0xF0000000u) == 0x10000000u ? (code & 0x0FFFFFFFu) : code;
}

std::wstring_view bugcheckName(std::uint32_t code) {
    code = normalizeBugcheck(code);
    for (const auto& [c, name] : kBugchecks)
        if (c == code) return name;
    return {};
}

std::wstring formatBugcheck(std::uint32_t code) {
    code = normalizeBugcheck(code);
    std::wstring s = hex(code, 8);
    if (const std::wstring_view n = bugcheckName(code); !n.empty()) s += L" (" + std::wstring(n) + L")";
    return s;
}

std::wstring_view wheaErrorSourceName(std::uint64_t source) {
    return source < kWheaSources.size() ? kWheaSources[source] : std::wstring_view{};
}

std::optional<ClassifiedEvent> classify(const EventRecord& r) {
    ClassifiedEvent e;
    e.timeUnixMs = r.timeUnixMs;
    e.provider = r.provider;
    e.eventId = r.eventId;
    e.level = r.level;
    e.message = firstLine(r.message);
    const std::wstring_view p = r.provider;
    const std::uint32_t id = r.eventId;

    if (equalsNoCase(p, L"Microsoft-Windows-WHEA-Logger")) {
        if (r.level == Level::Critical || r.level == Level::Error) e.signal = Signal::WheaFatal;
        else if (r.level == Level::Warning) e.signal = Signal::WheaCorrected;
        else return std::nullopt;
        const bool fatal = e.signal == Signal::WheaFatal;
        e.summary = fatal ? L"Fatal (uncorrected) hardware error reported by WHEA"
                          : L"Corrected hardware error reported by WHEA";
        if (const std::wstring src = firstData(r, {L"ErrorSource"}); !src.empty()) {
            const auto v = parseUInt64(src);
            const std::wstring_view name = v ? wheaErrorSourceName(*v) : std::wstring_view{};
            e.detail = L"Error source: " + (name.empty() ? src : std::wstring(name));
        }
        return e;
    }
    if (id == 1001 && (equalsNoCase(p, L"Microsoft-Windows-WER-SystemErrorReporting") || equalsNoCase(p, L"BugCheck"))) {
        e.signal = Signal::BugCheck;
        e.origin = Origin::BugCheck1001;
        if (const auto code = parseCode(firstData(r, {L"param1", L"BugcheckCode"}))) e.bugcheckCode = normalizeBugcheck(*code);
        e.summary = L"The computer restarted after a bug check (blue screen)";
        if (e.bugcheckCode) e.detail = L"Stop code " + formatBugcheck(*e.bugcheckCode);
        return e;
    }
    if (id == 41 && equalsNoCase(p, L"Microsoft-Windows-Kernel-Power")) {
        e.origin = Origin::KernelPower41;
        const auto code = parseCode(firstData(r, {L"BugcheckCode"}));
        if (code && *code != 0) {
            e.signal = Signal::BugCheck;
            e.bugcheckCode = normalizeBugcheck(*code);
            e.summary = L"The system rebooted after a bug check without cleanly shutting down first";
            e.detail = L"Stop code " + formatBugcheck(*e.bugcheckCode);
        } else {
            e.signal = Signal::UnexpectedShutdown;
            e.summary = L"The system rebooted without cleanly shutting down first (power loss, hang or reset)";
            e.detail = kernelPower41Detail(r);
        }
        return e;
    }
    if (id == 6008 && equalsNoCase(p, L"EventLog")) {
        e.signal = Signal::UnexpectedShutdown;
        e.origin = Origin::EventLog6008;
        e.summary = L"The previous system shutdown was unexpected";
        return e;
    }
    if (isStorageProvider(p) && (id == 7 || id == 11 || id == 51 || id == 129 || id == 153) && atLeastWarning(r.level)) {
        e.signal = Signal::DiskError;
        e.summary = diskSummary(id);
        e.detail = firstData(r, {L"param1", L"DeviceName"});
        return e;
    }
    if ((equalsNoCase(p, L"Microsoft-Windows-Ntfs") || equalsNoCase(p, L"Ntfs")) &&
        (id == 55 || (id == 98 && atLeastWarning(r.level)))) {
        e.signal = Signal::FsCorruption;
        e.summary = id == 55 ? L"NTFS found corruption in the file system structure"
                             : L"Volume needs a disk check (NTFS reported corruption)";
        e.detail = firstData(r, {L"DriveName", L"VolumeName", L"DeviceName", L"param1"});
        return e;
    }
    if (id == 4101 && equalsNoCase(p, L"Display")) {
        e.signal = Signal::GpuReset;
        e.summary = L"Display driver stopped responding and was recovered (TDR)";
        e.detail = firstData(r, {L"param1"});
        return e;
    }
    if (id == 1000 && equalsNoCase(p, L"Application Error")) {
        e.signal = Signal::AppCrash;
        e.summary = L"Application crashed";
        const std::wstring app = firstData(r, {L"AppName", L"param1"});
        const std::wstring module = firstData(r, {L"ModuleName", L"param4"});
        e.detail = app.empty() ? std::wstring{} : app + (module.empty() ? L"" : L" (faulting module " + module + L")");
        return e;
    }
    if (id == 1002 && equalsNoCase(p, L"Application Hang")) {
        e.signal = Signal::AppHang;
        e.summary = L"Application stopped responding and was closed";
        e.detail = firstData(r, {L"AppName", L"param1"});
        return e;
    }
    return std::nullopt;
}

std::vector<EventQuery> eventQueries(int days) {
    const std::wstring when = L"TimeCreated[timediff(@SystemTime) <= " +
                              std::to_wstring(static_cast<std::int64_t>(days) * 86'400'000) + L"]";
    auto select = [&](std::wstring_view providers, std::wstring_view ids) {
        std::wstring x = L"*[System[" + when + L" and Provider[" + std::wstring(providers) + L"]";
        if (!ids.empty()) x += L" and (" + std::wstring(ids) + L")";
        return x + L"]]";
    };
    std::wstring storage;
    for (std::wstring_view p : kStorageProviders) {
        if (!storage.empty()) storage += L" or ";
        storage += L"@Name='" + std::wstring(p) + L"'";
    }
    return {
        {L"System", select(L"@Name='Microsoft-Windows-WHEA-Logger'", L"")},
        {L"System", select(L"@Name='Microsoft-Windows-Kernel-Power'", L"EventID=41")},
        {L"System", select(L"@Name='Microsoft-Windows-WER-SystemErrorReporting' or @Name='BugCheck'", L"EventID=1001")},
        {L"System", select(L"@Name='EventLog'", L"EventID=6008")},
        {L"System", select(storage, L"EventID=7 or EventID=11 or EventID=51 or EventID=129 or EventID=153")},
        {L"System", select(L"@Name='Microsoft-Windows-Ntfs' or @Name='Ntfs'", L"EventID=55 or EventID=98")},
        {L"System", select(L"@Name='Display'", L"EventID=4101")},
        {L"Application", select(L"@Name='Application Error'", L"EventID=1000")},
        {L"Application", select(L"@Name='Application Hang'", L"EventID=1002")},
    };
}

}  // namespace pchc::events
