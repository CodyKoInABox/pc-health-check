#include "platform/memory.h"

#include <windows.h>
#include <psapi.h>

#include "core/memory/diagnostics.h"
#include "platform/eventlog.h"
#include "platform/firmware.h"
#include "platform/registry.h"
#include "platform/win_error.h"
#include "platform/wmi.h"

namespace pchc::platform {
namespace {

Result<memory::SmbiosMemory> smbiosMemory() {
    const auto table = readSmbios();
    if (!table) return Result<memory::SmbiosMemory>::fail(table.error());
    return memory::SmbiosMemory{memoryArrays(*table), memoryDevices(*table)};
}

Result<std::uint64_t> installedKB() {
    ULONGLONG kb = 0;
    if (!GetPhysicallyInstalledSystemMemory(&kb))
        return Result<std::uint64_t>::fail(L"GetPhysicallyInstalledSystemMemory: " + win32ErrorMessage(GetLastError()));
    return static_cast<std::uint64_t>(kb);
}

Result<memory::PerformanceInfo> performanceInfo() {
    PERFORMANCE_INFORMATION pi{};
    pi.cb = sizeof pi;
    if (!GetPerformanceInfo(&pi, sizeof pi))
        return Result<memory::PerformanceInfo>::fail(L"GetPerformanceInfo: " + win32ErrorMessage(GetLastError()));
    const std::uint64_t page = pi.PageSize;
    return memory::PerformanceInfo{pi.PhysicalTotal * page, pi.CommitTotal * page, pi.CommitLimit * page, pi.CommitPeak * page};
}

Result<std::vector<std::wstring>> pagingFiles() {
    const auto key = RegKey::open(RegHive::LocalMachine, L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Memory Management");
    if (!key) return Result<std::vector<std::wstring>>::fail(key.error());
    auto multi = key->readMultiString(L"PagingFiles");
    if (multi) return multi;
    // Some systems (and Wine) store a single entry as REG_SZ.
    if (auto single = key->readString(L"PagingFiles")) return std::vector<std::wstring>{*single};
    return multi;
}

std::uint32_t mb(const WmiRow& row, const wchar_t* name) {
    const Value* v = row.find(name);
    const auto* n = v ? std::get_if<std::int64_t>(v) : nullptr;
    return n && *n > 0 ? static_cast<std::uint32_t>(*n) : 0;
}

Result<std::vector<memory::PageFileUsage>> pageFileUsage() {
    auto wmi = WmiConnection::connect();
    if (!wmi) return Result<std::vector<memory::PageFileUsage>>::fail(wmi.error());
    WmiQueryOptions options;
    options.maxRows = 32;
    options.timeoutMs = 5000;
    auto rows = wmi->query(L"SELECT Name, AllocatedBaseSize, CurrentUsage, PeakUsage FROM Win32_PageFileUsage", options);
    if (!rows) return Result<std::vector<memory::PageFileUsage>>::fail(rows.error());
    std::vector<memory::PageFileUsage> out;
    for (const WmiRow& row : rows->rows) {
        const Value* name = row.find(L"Name");
        const auto* n = name ? std::get_if<std::wstring>(name) : nullptr;
        out.push_back({n ? *n : std::wstring(L"page file"), mb(row, L"AllocatedBaseSize"), mb(row, L"CurrentUsage"), mb(row, L"PeakUsage")});
    }
    return out;
}

Result<std::vector<events::EventRecord>> diagnosticEvents(const std::atomic<bool>* cancel) {
    EventReadOptions options;
    options.maxRecords = 16;  // Two events per run; the newest runs are enough.
    options.formatMessages = false;
    options.cancel = cancel;
    auto r = readEvents(L"System", memory::memoryDiagnosticsXPath(), options);
    if (!r) return Result<std::vector<events::EventRecord>>::fail(r.error());
    return std::move(r->records);
}

}  // namespace

memory::MemoryRaw gatherMemoryRaw(const std::atomic<bool>* cancel) {
    memory::MemoryRaw raw;
    raw.smbios = smbiosMemory();
    raw.installedKB = installedKB();
    raw.performance = performanceInfo();
    raw.pagingFiles = pagingFiles();
    raw.pageFileUsage = pageFileUsage();
    raw.diagnosticEvents = diagnosticEvents(cancel);
    return raw;
}

}  // namespace pchc::platform
