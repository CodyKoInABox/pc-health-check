// CPUID decoding (Intel SDM vol. 2A "CPUID"; AMD APM vol. 3 "CPUID"). Pure: the platform layer
// executes CPUID and hands the raw registers over, so decoding is unit-tested with known values.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace pchc::cpu {

struct CpuidRegs {
    std::uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;
};

struct CpuidEntry {
    std::uint32_t leaf = 0, subleaf = 0;
    CpuidRegs regs;
};

// The leaves the platform read. Only leaves within the reported maximum are ever included.
struct CpuidDump {
    std::vector<CpuidEntry> entries;
    const CpuidRegs* find(std::uint32_t leaf, std::uint32_t subleaf = 0) const;
};

// Leaves the platform layer should read: basic 0, 1, 7, 0x16 and extended 0x80000000-4, plus the
// hypervisor leaf 0x40000000 when CPUID.1:ECX[31] says a hypervisor is present.
std::vector<std::uint32_t> leavesToRead(std::uint32_t maxBasic, std::uint32_t maxExtended);

struct CpuidInfo {
    std::wstring vendor;  // "GenuineIntel", "AuthenticAMD"
    std::optional<std::wstring> brand;
    unsigned family = 0, model = 0, stepping = 0;  // Display values (extended fields applied).
    std::uint32_t signature = 0;                   // CPUID.1:EAX
    std::vector<std::wstring> features;            // Notable instruction-set extensions, in a fixed order.
    bool x64 = false;
    bool virtualizationSupported = false;  // VT-x (CPUID.1:ECX[5]) or AMD-V (CPUID.80000001h:ECX[2])
    bool hypervisorPresent = false;        // CPUID.1:ECX[31]
    std::optional<std::wstring> hypervisorVendor;  // CPUID.40000000h, e.g. "Microsoft Hv"
    bool hybrid = false;                   // CPUID.7.0:EDX[15] (Intel hybrid architecture)
    // CPUID.16h (Intel only; 0 means not reported).
    std::optional<std::uint32_t> baseMHz, maxMHz, busMHz;
};

// Unavailable when leaf 0 is missing (the dump is empty).
std::optional<CpuidInfo> decodeCpuid(const CpuidDump& dump);

}  // namespace pchc::cpu
