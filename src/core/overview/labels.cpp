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
