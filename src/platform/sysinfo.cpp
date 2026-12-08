#include "platform/sysinfo.h"

#include <bit>
#include <cstddef>
#include <vector>

#include "platform/dll.h"
#include "platform/files.h"
#include "platform/firmware.h"
#include "platform/registry.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

using overview::CpuTopology;

// One registry key opened once; every value read from it carries the same failure if the key
// cannot be opened.
class KeyReader {
public:
    KeyReader(std::wstring_view subKey) : key_(RegKey::open(RegHive::LocalMachine, subKey)) {}
    Result<std::wstring> text(std::wstring_view name) const {
        return key_ ? key_->readString(name) : Result<std::wstring>::fail(key_.error());
    }
    Result<std::int64_t> number(std::wstring_view name) const {
        return key_ ? key_->readInteger(name) : Result<std::int64_t>::fail(key_.error());
    }

private:
    Result<RegKey> key_;
};

// TBS (tbs.dll) is loaded at run time: Tbsi_GetDeviceInfo is not available on every Windows
// build, and a missing DLL must read as "unavailable", not stop the program from starting.
struct TpmDeviceInfo {
    UINT32 structVersion, tpmVersion, tpmInterfaceType, tpmImpRevision;
};
constexpr UINT32 kTbsSuccess = 0;
constexpr UINT32 kTbsTpmNotFound = 0x8028400F;
using TbsiGetDeviceInfo = UINT32(WINAPI*)(UINT32 size, void* info);

// PROCESSOR_RELATIONSHIP.EfficiencyClass is the byte right after Flags (documented layout). Older
// MinGW headers (the CI cross-compiler) still call it Reserved[0], so read it by position.
BYTE efficiencyClass(const PROCESSOR_RELATIONSHIP& core) {
    static_assert(offsetof(PROCESSOR_RELATIONSHIP, Flags) == 0, "Flags is the first member");
    return reinterpret_cast<const BYTE*>(&core.Flags)[1];
}

}  // namespace

std::int64_t nowUnixMs() {
    FILETIME ft;
    GetSystemTimeAsFileTime(&ft);
    const std::uint64_t ticks = (static_cast<std::uint64_t>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
    constexpr std::uint64_t kEpochDiff100ns = 116444736000000000ull;  // 1601-01-01 to 1970-01-01.
    return ticks >= kEpochDiff100ns ? static_cast<std::int64_t>((ticks - kEpochDiff100ns) / 10000) : 0;
}

std::int64_t uptimeMs() { return static_cast<std::int64_t>(GetTickCount64()); }

Result<CpuTopology> cpuTopology() {
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || length == 0)
        return Result<CpuTopology>::fail(L"GetLogicalProcessorInformationEx: " + win32ErrorMessage(GetLastError()));
    std::vector<std::uint8_t> buffer(length);
    if (!GetLogicalProcessorInformationEx(RelationAll, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buffer.data()), &length))
        return Result<CpuTopology>::fail(L"GetLogicalProcessorInformationEx: " + win32ErrorMessage(GetLastError()));

    CpuTopology t;
    std::vector<BYTE> classes;  // Efficiency class of every physical core.
    for (std::size_t offset = 0; offset + sizeof(DWORD) * 2 <= length;) {
        const auto* info = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + offset);
        if (info->Size == 0 || offset + info->Size > length) break;  // Corrupt entry: stop, keep what we have.
        if (info->Relationship == RelationProcessorPackage) {
            ++t.packages;
        } else if (info->Relationship == RelationProcessorCore) {
            ++t.physicalCores;
            classes.push_back(efficiencyClass(info->Processor));
            for (WORD g = 0; g < info->Processor.GroupCount; ++g)
                t.logicalProcessors += static_cast<std::uint32_t>(std::popcount(static_cast<std::uint64_t>(info->Processor.GroupMask[g].Mask)));
        }
        offset += info->Size;
    }
    if (t.physicalCores == 0 || t.logicalProcessors == 0)
        return Result<CpuTopology>::fail(L"GetLogicalProcessorInformationEx returned no processor cores");
    BYTE best = 0, lowest = 255;
    for (BYTE c : classes) {
        best = c > best ? c : best;
        lowest = c < lowest ? c : lowest;
    }
    if (best != lowest)  // More than one efficiency class: a hybrid CPU.
        for (BYTE c : classes) (c == best ? t.performanceCores : t.efficientCores)++;
    return t;
}

Result<overview::MemoryStatus> memoryStatus() {
    MEMORYSTATUSEX m{};
    m.dwLength = sizeof m;
    if (!GlobalMemoryStatusEx(&m)) return Result<overview::MemoryStatus>::fail(L"GlobalMemoryStatusEx: " + win32ErrorMessage(GetLastError()));
    // ullTotalPageFile is the commit limit (RAM plus page files), ullAvailPageFile what is left of it.
    return overview::MemoryStatus{m.ullTotalPhys, m.ullAvailPhys, m.dwMemoryLoad, m.ullTotalPageFile, m.ullAvailPageFile};
}

Result<overview::TpmInfo> tpmInfo() {
    auto lib = DynamicLibrary::loadSystem(L"tbs.dll");
    if (!lib) return Result<overview::TpmInfo>::fail(L"tbs.dll is not available (" + lib.error() + L")");
    const auto getInfo = lib->proc<TbsiGetDeviceInfo>("Tbsi_GetDeviceInfo");
    if (!getInfo) return Result<overview::TpmInfo>::fail(L"this Windows version does not provide Tbsi_GetDeviceInfo");
    TpmDeviceInfo info{};
    const UINT32 rc = getInfo(sizeof info, &info);
    if (rc == kTbsTpmNotFound) return overview::TpmInfo{false, 0};
    if (rc != kTbsSuccess) return Result<overview::TpmInfo>::fail(L"Tbsi_GetDeviceInfo: " + hresultMessage(static_cast<HRESULT>(rc)));
    return overview::TpmInfo{true, info.tpmVersion};
}

Result<overview::FirmwareMode> firmwareMode() {
    const auto type = firmwareType();
    if (!type) return Result<overview::FirmwareMode>::fail(type.error());
    switch (*type) {
        case FirmwareType::Bios: return overview::FirmwareMode::LegacyBios;
        case FirmwareType::Uefi: return overview::FirmwareMode::Uefi;
        case FirmwareType::Unknown: break;
    }
    return Result<overview::FirmwareMode>::fail(L"GetFirmwareType could not determine the firmware type");
}

overview::SystemRaw gatherSystemRaw() {
    overview::SystemRaw raw;
    raw.nowUnixMs = nowUnixMs();
    raw.uptimeMs = uptimeMs();

    const std::wstring name = computerName();
    raw.computerName = name.empty() ? Result<std::wstring>::fail(L"GetComputerNameExW returned no name") : Result<std::wstring>(name);

    const KeyReader os(L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion");
    raw.os.productName = os.text(L"ProductName");
    raw.os.editionId = os.text(L"EditionID");
    raw.os.displayVersion = os.text(L"DisplayVersion");
    raw.os.releaseId = os.text(L"ReleaseId");
    raw.os.buildNumber = os.text(L"CurrentBuildNumber");
    raw.os.ubr = os.number(L"UBR");
    raw.os.installDateUnixS = os.number(L"InstallDate");

    raw.machine.smbios = readSmbios();
    const KeyReader bios(L"HARDWARE\\DESCRIPTION\\System\\BIOS");
    raw.machine.registry = {bios.text(L"SystemManufacturer"), bios.text(L"SystemProductName"), bios.text(L"BIOSVendor"),
                            bios.text(L"BIOSVersion"),        bios.text(L"BIOSReleaseDate"),   bios.text(L"BaseBoardManufacturer"),
                            bios.text(L"BaseBoardProduct")};

    const KeyReader cpu(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0");
    raw.cpu.brand = cpu.text(L"ProcessorNameString");
    raw.cpu.vendor = cpu.text(L"VendorIdentifier");
    raw.cpu.identifier = cpu.text(L"Identifier");
    raw.cpu.nominalMHz = cpu.number(L"~MHz");
    raw.cpu.topology = cpuTopology();
    raw.cpu.smbios = raw.machine.smbios;

    raw.memory.status = memoryStatus();
    raw.memory.smbios = raw.machine.smbios;

    raw.firmwareMode = firmwareMode();
    raw.uefiSecureBootEnabled = KeyReader(L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State").number(L"UEFISecureBootEnabled");
    raw.tpm = tpmInfo();
    return raw;
}

}  // namespace pchc::platform
