#include "core/overview/labels.h"

#include <iterator>

namespace pchc::overview {
namespace {

struct Label {
    std::wstring_view key, text;
};

constexpr Label kLabels[] = {
    {L"os.name", L"Name"},
    {L"os.edition", L"Edition"},
    {L"os.version", L"Version"},
    {L"os.build", L"Build"},
    {L"os.install_date", L"Installed"},
    {L"os.last_boot", L"Last boot"},
    {L"os.uptime", L"Uptime"},
    {L"computer.name", L"Computer name"},
    {L"computer.manufacturer", L"Manufacturer"},
    {L"computer.model", L"Model"},
    {L"computer.chassis", L"Chassis type"},
    {L"board.manufacturer", L"Board manufacturer"},
    {L"board.model", L"Board model"},
    {L"firmware.mode", L"Boot mode"},
    {L"bios.vendor", L"BIOS vendor"},
    {L"bios.version", L"BIOS version"},
    {L"bios.date", L"BIOS date"},
    {L"bios.age_years", L"BIOS age"},
    {L"smbios.version", L"SMBIOS version"},
    {L"security.secure_boot", L"Secure Boot"},
    {L"security.tpm_present", L"TPM present"},
    {L"security.tpm_version", L"TPM version"},
    {L"cpu.name", L"Name"},
    {L"cpu.vendor", L"Vendor"},
    {L"cpu.identifier", L"Identifier"},
    {L"cpu.nominal_mhz", L"Nominal clock"},
    {L"cpu.max_mhz", L"Maximum clock (firmware)"},
    {L"cpu.sockets", L"Sockets"},
    {L"cpu.cores", L"Cores"},
    {L"cpu.threads", L"Threads"},
    {L"cpu.hybrid_layout", L"Hybrid layout"},
    {L"cpu.signature", L"Family / model / stepping"},
    {L"cpu.microcode", L"Microcode revision"},
    {L"cpu.packages", L"Packages"},
    {L"cpu.performance_cores", L"Performance cores"},
    {L"cpu.efficient_cores", L"Efficient cores"},
    {L"cpu.smt", L"Simultaneous multithreading"},
    {L"cpu.numa_nodes", L"NUMA nodes"},
    {L"cpu.caches", L"Caches"},
    {L"cpu.cache_l1d", L"L1 data cache"},
    {L"cpu.cache_l1i", L"L1 instruction cache"},
    {L"cpu.cache_l1", L"L1 cache"},
    {L"cpu.cache_l2", L"L2 cache"},
    {L"cpu.cache_l3", L"L3 cache"},
    {L"cpu.cache_l4", L"L4 cache"},
    {L"cpu.instruction_sets", L"Instruction sets"},
    {L"cpu.virtualization_supported", L"Virtualization (VT-x / AMD-V)"},
    {L"cpu.virtualization_enabled", L"Virtualization enabled in firmware"},
    {L"cpu.hypervisor_present", L"Running on a hypervisor"},
    {L"cpu.hypervisor", L"Hypervisor"},
    {L"cpu.base_mhz", L"Base clock"},
    {L"cpu.max_boost_mhz", L"Maximum boost clock"},
    {L"cpu.effective_mhz", L"Effective clock (average)"},
    {L"cpu.utilization_pct", L"Utilization (average)"},
    {L"cpu.performance_limit_pct", L"Performance limit (lowest)"},
    {L"cpu.thermal_throttling_observed", L"Throttling observed"},
    {L"cpu.temperature_c", L"Die temperature"},
    {L"acpi.zone_temperature_c", L"Zone temperature"},
    {L"power.plan_name", L"Power plan"},
    {L"power.plan_guid", L"Power plan GUID"},
    {L"power.on_ac", L"On mains power"},
    {L"memory.installed_gib", L"Installed"},
    {L"memory.usable_gib", L"Usable by Windows"},
    {L"memory.available_gib", L"Available now"},
    {L"memory.load_pct", L"In use"},
    {L"memory.slots_total", L"Slots"},
    {L"memory.slots_populated", L"Slots in use"},
    {L"memory.type", L"Type"},
    {L"memory.rated_mhz", L"Rated speed (slowest module)"},
    {L"memory.configured_mhz", L"Running speed (slowest module)"},
    {L"memory.commit_pct", L"Commit charge"},
    {L"memory.speed", L"Speed"},
    {L"memory.ecc", L"Error correction (ECC)"},
};

}  // namespace

std::wstring_view propertyLabel(std::wstring_view key) {
    for (const Label& l : kLabels)
        if (l.key == key) return l.text;
    return key;
}

}  // namespace pchc::overview
