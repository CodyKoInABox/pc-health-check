// Builds the "system overview" components and findings from raw system data.
//
// Pure: the platform layer gathers a SystemRaw, this decides what is shown, in which
// component, and what the findings say. Anything that could not be read is an Unavailable
// property with its reason (never a guess or a default).
//
// Component ids start with "system/". The UI shows those on the System tab, and the fact keys
// follow the rules engine's schema (security.secure_boot, bios.age_years) so rules can read them:
// Secure Boot lives on a Security component, BIOS age on a Configuration component, because
// the rules look at facts by component category.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "core/model.h"
#include "core/overview/hardware_summary.h"
#include "core/overview/machine_identity.h"
#include "core/overview/os_identity.h"
#include "core/result.h"

namespace pchc::overview {

enum class FirmwareMode { LegacyBios, Uefi };

struct TpmInfo {
    bool present = false;
    std::uint32_t specMajor = 0;  // 1 = TPM 1.2, 2 = TPM 2.0, 0 = not reported.
};

struct SystemRaw {
    std::int64_t nowUnixMs = 0;
    Result<std::wstring> computerName;
    OsRegistry os;
    Result<std::int64_t> uptimeMs;  // Milliseconds since Windows started (GetTickCount64).
    MachineRaw machine;             // `machine.nowUnixMs` is filled from `nowUnixMs`.
    CpuRaw cpu;
    MemoryRaw memory;
    Result<FirmwareMode> firmwareMode;
    Result<std::int64_t> uefiSecureBootEnabled;  // Registry ...\Control\SecureBoot\State\UEFISecureBootEnabled
    Result<TpmInfo> tpm;
};

struct SystemOverview {
    std::vector<Component> components;
    std::vector<Finding> findings;
};

// Secure Boot as a bool, or unavailable with the reason: legacy BIOS (not applicable), no
// state published, or a read failure.
Result<bool> interpretSecureBoot(const Result<FirmwareMode>& mode, const Result<std::int64_t>& registryValue);

SystemOverview buildSystemOverview(const SystemRaw& raw);

// Component id prefix and the check the UI uses to route components to the System tab.
inline constexpr std::wstring_view kSystemIdPrefix = L"system/";
inline bool isOverviewComponent(std::wstring_view id) { return id.substr(0, kSystemIdPrefix.size()) == kSystemIdPrefix; }

}  // namespace pchc::overview
