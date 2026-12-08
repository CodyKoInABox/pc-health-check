#include "core/gpu/labels.h"

namespace pchc::gpu {
namespace {

struct Label {
    std::wstring_view key, text;
};

constexpr Label kLabels[] = {
    {L"gpu.name", L"Name"},
    {L"gpu.vendor", L"Vendor"},
    {L"gpu.type", L"Type"},
    {L"gpu.pci_ids", L"PCI IDs"},
    {L"gpu.pci_bus", L"PCI bus"},
    {L"gpu.luid", L"Adapter LUID"},
    {L"gpu.dxgi_other_luid", L"Also listed by DXGI as LUID"},
    {L"gpu.dedicated_memory_mb", L"Dedicated video memory"},
    {L"gpu.shared_memory_mb", L"Shared system memory"},
    {L"gpu.vram_budget_mb", L"Video memory budget (per program)"},
    {L"gpu.nvml_memory_total_mb", L"Video memory (driver)"},
    {L"gpu.nvml_memory_used_mb", L"Video memory used (driver)"},
    {L"gpu.driver_version", L"Driver version"},
    {L"gpu.nvidia_driver_version", L"NVIDIA driver version"},
    {L"gpu.driver_date", L"Driver date"},
    {L"gpu.driver_age_days", L"Driver age (days)"},
    {L"gpu.driver_provider", L"Driver provider"},
    {L"gpu.pcie_link_width", L"PCIe link width (now)"},
    {L"gpu.pcie_max_link_width", L"PCIe link width (max)"},
    {L"gpu.pcie_link_speed", L"PCIe link speed (now)"},
    {L"gpu.pcie_max_link_speed", L"PCIe link speed (max)"},
    {L"gpu.sensors", L"Sensor source"},
    {L"gpu.temperature_c", L"Temperature"},
    {L"gpu.temperature_slowdown_c", L"Slowdown temperature"},
    {L"gpu.temperature_shutdown_c", L"Shutdown temperature"},
    {L"gpu.temperature_max_operating_c", L"Max operating temperature"},
    {L"gpu.fan_percent", L"Fan speed"},
    {L"gpu.clock_graphics_mhz", L"Graphics clock"},
    {L"gpu.clock_graphics_max_mhz", L"Graphics clock (max)"},
    {L"gpu.clock_memory_mhz", L"Memory clock"},
    {L"gpu.clock_memory_max_mhz", L"Memory clock (max)"},
    {L"gpu.power_w", L"Power draw"},
    {L"gpu.power_limit_w", L"Power limit"},
    {L"gpu.clocks_event_reasons", L"Clock limit reasons (bits)"},
    {L"gpu.clocks_event_reasons_text", L"Clock limit reasons"},
    {L"gpu.utilization_percent", L"GPU load"},
    {L"gpu.memory_controller_utilization_percent", L"Memory controller load"},
    {L"gpu.performance_state", L"Performance state"},
    {L"gpu.ecc", L"ECC memory"},
    {L"gpu.ecc_enabled", L"ECC enabled"},
    {L"gpu.ecc_uncorrected_aggregate", L"ECC uncorrected errors (lifetime)"},
    {L"gpu.ecc_uncorrected_volatile", L"ECC uncorrected errors (since driver load)"},
    {L"gpu.ecc_corrected_aggregate", L"ECC corrected errors (lifetime)"},
    {L"gpu.ecc_corrected_volatile", L"ECC corrected errors (since driver load)"},
};

}  // namespace

std::wstring_view propertyLabel(std::wstring_view key) {
    for (const Label& l : kLabels)
        if (l.key == key) return l.text;
    return key;
}

}  // namespace pchc::gpu
