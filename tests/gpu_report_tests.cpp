#include <cwchar>

#include "core/gpu/gpu_report.h"
#include "core/gpu/labels.h"
#include "core/rules/facts.h"
#include "fake_nvml.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::gpu;
namespace fact = pchc::rules::fact;
namespace fake = pchc::test::fakenvml;

namespace {

constexpr std::int64_t kNow = 1'796'200'000'000;  // 2026-12-01
constexpr std::int64_t kDay = 86'400'000;

DxgiAdapter rtx() {
    DxgiAdapter a;
    a.description = L"NVIDIA GeForce RTX 3060";
    a.vendorId = 0x10DE;
    a.deviceId = 0x2503;
    a.subsystemId = 0x397D1462;
    a.revision = 0xA1;
    a.dedicatedVideoBytes = 12ull << 30;
    a.sharedSystemBytes = 16ull << 30;
    a.luidLow = 0x1234;
    a.localBudgetBytes = std::uint64_t{11'000} << 20;
    a.unifiedMemory = false;
    return a;
}

DxgiAdapter intel() {
    DxgiAdapter a;
    a.description = L"Intel(R) UHD Graphics 770";
    a.vendorId = 0x8086;
    a.deviceId = 0x4680;
    a.subsystemId = 0x7D251462;
    a.unifiedMemory = true;
    return a;
}

DisplayDevice rtxDevice() {
    DisplayDevice d;
    d.description = L"NVIDIA GeForce RTX 3060";
    d.hardwareId = L"PCI\\VEN_10DE&DEV_2503&SUBSYS_397D1462&REV_A1";
    d.busNumber = 1;
    d.driverVersion = Result<std::wstring>(std::wstring(L"32.0.15.6636"));
    d.driverDateUnixMs = Result<std::int64_t>(kNow - 800 * kDay);
    d.driverProvider = L"NVIDIA";
    d.linkWidth = Result<std::uint32_t>(8u);
    d.maxLinkWidth = Result<std::uint32_t>(16u);
    d.linkSpeed = Result<std::uint32_t>(1u);
    d.maxLinkSpeed = Result<std::uint32_t>(4u);
    return d;
}

const Property* prop(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}
std::int64_t intOf(const Component& c, std::wstring_view key) {
    const Property* p = prop(c, key);
    const auto* v = p ? std::get_if<std::int64_t>(&p->value) : nullptr;
    return v ? *v : -1;
}
std::wstring textOf(const Component& c, std::wstring_view key) {
    const Property* p = prop(c, key);
    if (!p) return L"<missing>";
    if (const auto* u = std::get_if<Unavailable>(&p->value)) return L"N/A: " + u->reason;
    return formatValue(p->value);
}

}  // namespace

TEST_CASE("gpu report: NVIDIA card with device properties and NVML") {
    fake::reset();
    GpuInputs in;
    in.nowMs = kNow;
    in.adapters = std::vector<DxgiAdapter>{rtx(), intel()};
    in.devices = std::vector<DisplayDevice>{rtxDevice()};
    in.nvml = Result<NvmlSnapshot>(readNvml(fake::table()));
    const auto cs = buildGpuComponents(in);
    CHECK(cs.size() == 2);
    if (cs.size() != 2) return;
    const Component& g = cs[0];
    CHECK(g.id == L"gpu/0" && g.category == Category::Graphics && g.name == L"NVIDIA GeForce RTX 3060");
    CHECK(textOf(g, L"gpu.vendor") == L"NVIDIA");
    CHECK(textOf(g, L"gpu.pci_ids") == L"VEN_10DE DEV_2503 SUBSYS_397D1462 REV_A1");
    CHECK(textOf(g, L"gpu.type") == L"Discrete (own video memory)");
    CHECK(intOf(g, L"gpu.dedicated_memory_mb") == 12288 && intOf(g, L"gpu.vram_budget_mb") == 11000);
    // DXGI's CurrentUsage is this program's own use (0 MB on a real PC with 2.8 GB in use): not reported.
    CHECK(prop(g, L"gpu.vram_used_mb") == nullptr);
    CHECK(textOf(g, L"gpu.driver_version") == L"32.0.15.6636");
    CHECK(intOf(g, fact::kGpuDriverAgeDays) == 800);
    // Link facts come from the device properties (every vendor), not NVML.
    CHECK(intOf(g, fact::kGpuPcieWidth) == 8 && intOf(g, fact::kGpuPcieMaxWidth) == 16);
    CHECK(prop(g, fact::kGpuPcieWidth)->source == L"Device properties (SetupAPI)");
    CHECK(textOf(g, L"gpu.pcie_link_speed") == L"PCIe 1.x (2.5 GT/s)");
    CHECK(textOf(g, L"gpu.pcie_max_link_speed") == L"PCIe 4.0 (16 GT/s)");
    CHECK(intOf(g, fact::kGpuTemperatureC) == 54 && intOf(g, fact::kGpuSlowdownTempC) == 95);
    CHECK(textOf(g, L"gpu.power_w") == L"98.3" && textOf(g, L"gpu.power_limit_w") == L"170");
    CHECK(textOf(g, L"gpu.clocks_event_reasons_text") == L"power limit");
    CHECK(textOf(g, L"gpu.nvidia_driver_version") == L"566.36");
    CHECK(textOf(g, L"gpu.performance_state") == L"P8");
    CHECK(prop(g, fact::kGpuEccEnabled) == nullptr);  // GeForce: no ECC fact, only a display note.
    CHECK(textOf(g, L"gpu.ecc") == L"Not supported by this GPU or driver (NVML)");

    const Component& i = cs[1];
    CHECK(textOf(i, L"gpu.type") == L"Integrated (shares system memory)");
    CHECK(textOf(i, fact::kGpuTemperatureC).find(L"N/A: Intel graphics expose no") == 0);
    CHECK(prop(i, fact::kGpuDriverAgeDays) == nullptr);  // No device properties matched.
    CHECK(prop(i, fact::kGpuPcieWidth) == nullptr);      // Integrated: no link reported, no claim.
}

TEST_CASE("gpu report: NVML fills the PCIe link when device properties lack it") {
    fake::reset();
    fake::state().gpus[0].width = 4;
    GpuInputs in;
    in.nowMs = kNow;
    in.adapters = std::vector<DxgiAdapter>{rtx()};
    DisplayDevice d = rtxDevice();
    d.linkWidth.reset();
    d.maxLinkWidth.reset();
    in.devices = std::vector<DisplayDevice>{d};
    in.nvml = Result<NvmlSnapshot>(readNvml(fake::table()));
    const Component g = buildGpuComponents(in).at(0);
    CHECK(intOf(g, fact::kGpuPcieWidth) == 4 && prop(g, fact::kGpuPcieWidth)->source == L"NVIDIA NVML");
}

TEST_CASE("gpu report: two identical cards are told apart by PCI bus") {
    fake::reset();
    fake::Gpu second;
    second.bus = 5;
    second.temps[0] = 81;
    fake::state().gpus[1] = second;
    GpuInputs in;
    in.nowMs = kNow;
    in.adapters = std::vector<DxgiAdapter>{rtx(), rtx()};
    DisplayDevice onBus5 = rtxDevice(), onBus1 = rtxDevice();
    onBus5.busNumber = 5;
    in.devices = std::vector<DisplayDevice>{onBus5, onBus1};  // Enumeration order differs from NVML's.
    in.nvml = Result<NvmlSnapshot>(readNvml(fake::table()));
    const auto cs = buildGpuComponents(in);
    CHECK(intOf(cs.at(0), L"gpu.pci_bus") == 5 && intOf(cs.at(0), fact::kGpuTemperatureC) == 81);
    CHECK(intOf(cs.at(1), L"gpu.pci_bus") == 1 && intOf(cs.at(1), fact::kGpuTemperatureC) == 54);
}

TEST_CASE("gpu report: missing NVML, AMD note, software adapters and DXGI failure") {
    GpuInputs in;
    in.nowMs = kNow;
    DxgiAdapter warp;
    warp.description = L"Microsoft Basic Render Driver";
    warp.vendorId = 0x1414;
    warp.software = true;
    DxgiAdapter amd;
    amd.description = L"AMD Radeon RX 6600";
    amd.vendorId = 0x1002;
    amd.deviceId = 0x73FF;
    in.adapters = std::vector<DxgiAdapter>{rtx(), warp, amd};
    in.devices = Result<std::vector<DisplayDevice>>::fail(L"SetupAPI failed");
    in.nvml = Result<NvmlSnapshot>::fail(L"nvml.dll could not be loaded from System32: not found");
    in.amdSensorsNote = L"AMD sensor reading is not implemented yet";
    const auto cs = buildGpuComponents(in);
    CHECK(cs.size() == 2);  // WARP skipped.
    CHECK(textOf(cs.at(0), fact::kGpuTemperatureC) == L"N/A: nvml.dll could not be loaded from System32: not found");
    CHECK(textOf(cs.at(0), L"gpu.driver_version") == L"N/A: SetupAPI failed");
    CHECK(textOf(cs.at(1), fact::kGpuTemperatureC) == L"N/A: AMD sensor reading is not implemented yet");

    GpuInputs noDxgi;
    noDxgi.nowMs = kNow;
    noDxgi.adapters = Result<std::vector<DxgiAdapter>>::fail(L"CreateDXGIFactory1 failed");
    noDxgi.devices = std::vector<DisplayDevice>{rtxDevice()};
    const auto fallback = buildGpuComponents(noDxgi);
    CHECK(fallback.size() == 1 && textOf(fallback[0], L"gpu.dedicated_memory_mb") == L"N/A: CreateDXGIFactory1 failed");
    CHECK(intOf(fallback[0], fact::kGpuPcieWidth) == 8);
}

TEST_CASE("gpu labels: every property the GPU tab shows has a label") {
    fake::reset();
    fake::state().gpus[0].eccMode = gpu::nvml::kSuccess;
    fake::state().gpus[0].eccCurrent = gpu::nvml::kFeatureEnabled;
    GpuInputs in;
    in.nowMs = kNow;
    in.adapters = std::vector<DxgiAdapter>{rtx()};
    in.devices = std::vector<DisplayDevice>{rtxDevice()};
    in.nvml = Result<NvmlSnapshot>(readNvml(fake::table()));
    for (const Component& c : buildGpuComponents(in))
        for (const Property& p : c.properties) {
            const bool labelled = propertyLabel(p.key) != p.key;
            if (!labelled) std::wprintf(L"  unlabelled: %ls\n", p.key.c_str());
            CHECK(labelled);
        }
    CHECK(propertyLabel(L"gpu.something_new") == L"gpu.something_new");
}

TEST_CASE("gpu report: one GPU listed twice by DXGI is shown once") {
    // Real PC: DXGI listed an RTX 4060 Ti under two LUIDs with identical ids and memory, SetupAPI
    // and NVML one card; the second entry showed up as a card with no driver and "NVML did not
    // list this GPU".
    fake::reset();
    GpuInputs in;
    in.nowMs = kNow;
    DxgiAdapter ghost = rtx();
    ghost.luidLow = 0x4CA37;
    in.adapters = std::vector<DxgiAdapter>{rtx(), ghost};
    in.devices = std::vector<DisplayDevice>{rtxDevice()};
    in.nvml = Result<NvmlSnapshot>(readNvml(fake::table()));
    const auto cs = buildGpuComponents(in);
    CHECK(cs.size() == 1);
    if (cs.empty()) return;
    CHECK(textOf(cs[0], L"gpu.luid") == L"0x0000000000001234");
    CHECK(textOf(cs[0], L"gpu.dxgi_other_luid") == L"0x000000000004CA37");
    CHECK(intOf(cs[0], fact::kGpuTemperatureC) == 54);
}

TEST_CASE("gpu report: identical cards with their own devices stay separate") {
    fake::reset();
    GpuInputs in;
    in.nowMs = kNow;
    DxgiAdapter second = rtx();
    second.luidLow = 0x5678;
    DisplayDevice dev2 = rtxDevice();
    dev2.busNumber = 2;
    in.adapters = std::vector<DxgiAdapter>{rtx(), second};
    in.devices = std::vector<DisplayDevice>{rtxDevice(), dev2};
    const auto cs = buildGpuComponents(in);
    CHECK(cs.size() == 2);
    if (cs.size() == 2) CHECK(prop(cs[0], L"gpu.dxgi_other_luid") == nullptr && intOf(cs[1], L"gpu.pci_bus") == 2);
}

TEST_CASE("gpu report: without device properties, duplicates cannot be proven and are kept") {
    fake::reset();
    GpuInputs in;
    in.nowMs = kNow;
    DxgiAdapter second = rtx();
    second.luidLow = 0x5678;
    in.adapters = std::vector<DxgiAdapter>{rtx(), second};
    in.devices = Result<std::vector<DisplayDevice>>::fail(L"SetupAPI failed");
    CHECK(buildGpuComponents(in).size() == 2);
}
