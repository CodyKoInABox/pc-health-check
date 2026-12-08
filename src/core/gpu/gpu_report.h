// Turns what the GPU collector read (DXGI adapters, SetupAPI display devices, NVML) into one
// report component per graphics adapter, with the rule facts of core/rules/facts.h. Pure.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/gpu/nvml_reader.h"
#include "core/model.h"
#include "core/result.h"

namespace pchc::gpu {

inline constexpr const wchar_t* kGpuIdPrefix = L"gpu/";

struct DxgiAdapter {
    std::wstring description;
    std::uint32_t vendorId = 0, deviceId = 0, subsystemId = 0, revision = 0;
    std::uint64_t dedicatedVideoBytes = 0, dedicatedSystemBytes = 0, sharedSystemBytes = 0;
    std::uint32_t luidHigh = 0, luidLow = 0;
    bool software = false;  // DXGI_ADAPTER_FLAG_SOFTWARE (WARP / Basic Render Driver).
    // IDXGIAdapter3 local segment budget. Its CurrentUsage is this program's own use, not the
    // GPU's, so it is not read (NVML reports the whole GPU's use on NVIDIA).
    Result<std::uint64_t> localBudgetBytes = notRead<std::uint64_t>();
    Result<bool> unifiedMemory = notRead<bool>();  // D3D12 architecture UMA: integrated GPU.
};

// One "Display" class device from SetupAPI. Optional = the property is not reported by this
// device (no fact then); Result failure = reading it failed (unavailable with the reason).
struct DisplayDevice {
    std::wstring description;
    std::wstring hardwareId;  // First hardware ID, "PCI\VEN_...".
    std::optional<std::uint32_t> busNumber;
    std::optional<Result<std::wstring>> driverVersion;
    std::optional<Result<std::int64_t>> driverDateUnixMs;
    std::optional<std::wstring> driverProvider;
    std::optional<Result<std::uint32_t>> linkWidth, maxLinkWidth, linkSpeed, maxLinkSpeed;
};

struct GpuInputs {
    std::int64_t nowMs = 0;
    Result<std::vector<DxgiAdapter>> adapters = notRead<std::vector<DxgiAdapter>>();
    Result<std::vector<DisplayDevice>> devices = notRead<std::vector<DisplayDevice>>();
    // NVML: a snapshot, or why nvml.dll could not be used. Unset when no NVIDIA adapter exists.
    std::optional<Result<NvmlSnapshot>> nvml;
    // AMD sensor access: why it is unavailable (empty when no AMD adapter exists).
    std::wstring amdSensorsNote;
};

std::vector<Component> buildGpuComponents(const GpuInputs& in);

}  // namespace pchc::gpu
