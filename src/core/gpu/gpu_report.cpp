#include "core/gpu/gpu_report.h"

#include <cmath>
#include <cstdio>

#include "core/export/timefmt.h"
#include "core/gpu/pci.h"
#include "core/rules/facts.h"
#include "core/text.h"

namespace pchc::gpu {
namespace {

namespace fact = rules::fact;

constexpr const wchar_t* kSrcDxgi = L"DXGI";
constexpr const wchar_t* kSrcSetupApi = L"Device properties (SetupAPI)";
constexpr const wchar_t* kSrcNvml = L"NVIDIA NVML";
constexpr std::int64_t kDayMs = 86'400'000;

struct Builder {
    Component& c;
    void add(const wchar_t* key, Value v, const wchar_t* source, const wchar_t* unit = L"") {
        c.properties.push_back(Property{key, std::move(v), unit, source});
    }
    template <class T>
    void add(const wchar_t* key, const Result<T>& r, const wchar_t* source, const wchar_t* unit = L"") {
        if (r) add(key, Value{static_cast<std::int64_t>(*r)}, source, unit);
        else add(key, Value{Unavailable{r.error()}}, source, unit);
    }
};

std::int64_t mib(std::uint64_t bytes) { return static_cast<std::int64_t>(bytes / (1024ull * 1024ull)); }

std::wstring dateText(std::int64_t unixMs) {
    const auto t = exporting::civilFromUnixMs(unixMs);
    wchar_t buf[16];
    std::swprintf(buf, std::size(buf), L"%04d-%02d-%02d", t.year, t.month, t.day);
    return buf;
}

bool idsMatch(const DxgiAdapter& a, const PciIds& p, bool strict) {
    if (p.vendorId != a.vendorId || p.deviceId != a.deviceId) return false;
    if (!strict) return true;
    return (!p.subsystemId || *p.subsystemId == a.subsystemId) && (!p.revision || *p.revision == a.revision);
}

// Index of the display device that is this adapter, preferring an exact subsystem/revision match.
std::optional<std::size_t> matchDevice(const DxgiAdapter& a, const std::vector<DisplayDevice>& devices,
                                       std::vector<bool>& claimed) {
    for (bool strict : {true, false})
        for (std::size_t i = 0; i < devices.size(); ++i) {
            if (claimed[i]) continue;
            const auto ids = parsePciHardwareId(devices[i].hardwareId);
            if (ids && idsMatch(a, *ids, strict)) {
                claimed[i] = true;
                return i;
            }
        }
    return std::nullopt;
}

std::optional<std::size_t> matchNvml(const DxgiAdapter& a, const DisplayDevice* dev, const NvmlSnapshot& s,
                                     std::vector<bool>& claimed) {
    auto candidate = [&](std::size_t i) {
        const auto& pci = s.devices[i].pci;
        return !claimed[i] && pci && pci->vendorId == a.vendorId && pci->deviceId == a.deviceId &&
               pci->subsystemId == a.subsystemId;
    };
    if (dev && dev->busNumber)  // Two identical cards: the PCI bus tells them apart.
        for (std::size_t i = 0; i < s.devices.size(); ++i)
            if (candidate(i) && s.devices[i].pci->bus == *dev->busNumber) {
                claimed[i] = true;
                return i;
            }
    for (std::size_t i = 0; i < s.devices.size(); ++i)
        if (candidate(i)) {
            claimed[i] = true;
            return i;
        }
    return std::nullopt;
}

bool sameHardware(const DxgiAdapter& a, const DxgiAdapter& b) {
    return a.vendorId == b.vendorId && a.deviceId == b.deviceId && a.subsystemId == b.subsystemId &&
           a.revision == b.revision && a.description == b.description && a.dedicatedVideoBytes == b.dedicatedVideoBytes;
}

std::wstring luidText(const DxgiAdapter& a) { return hex((std::uint64_t{a.luidHigh} << 32) | a.luidLow, 16); }

void addDxgi(Builder& b, const DxgiAdapter& a) {
    b.add(L"gpu.vendor", Value{vendorName(a.vendorId)}, kSrcDxgi);
    b.add(L"gpu.pci_ids", Value{L"VEN_" + hex(a.vendorId, 4).substr(2) + L" DEV_" + hex(a.deviceId, 4).substr(2) +
                                L" SUBSYS_" + hex(a.subsystemId, 8).substr(2) + L" REV_" + hex(a.revision, 2).substr(2)},
          kSrcDxgi);
    if (a.unifiedMemory)
        b.add(L"gpu.type", Value{std::wstring(*a.unifiedMemory ? L"Integrated (shares system memory)" : L"Discrete (own video memory)")},
              L"Direct3D 12 architecture (UMA)");
    else
        b.add(L"gpu.type", Value{Unavailable{a.unifiedMemory.error()}}, L"Direct3D 12 architecture (UMA)");
    b.add(L"gpu.dedicated_memory_mb", Value{mib(a.dedicatedVideoBytes)}, kSrcDxgi, L"MB");
    b.add(L"gpu.shared_memory_mb", Value{mib(a.sharedSystemBytes)}, kSrcDxgi, L"MB");
    if (a.localBudgetBytes) b.add(L"gpu.vram_budget_mb", Value{mib(*a.localBudgetBytes)}, kSrcDxgi, L"MB");
    b.add(L"gpu.luid", Value{luidText(a)}, kSrcDxgi);
}

void addDevice(Builder& b, const DisplayDevice& d, std::int64_t nowMs) {
    if (d.driverVersion) {
        if (*d.driverVersion) b.add(L"gpu.driver_version", Value{**d.driverVersion}, kSrcSetupApi);
        else b.add(L"gpu.driver_version", Value{Unavailable{d.driverVersion->error()}}, kSrcSetupApi);
    }
    if (d.driverProvider) b.add(L"gpu.driver_provider", Value{*d.driverProvider}, kSrcSetupApi);
    if (d.driverDateUnixMs) {
        if (*d.driverDateUnixMs) {
            const std::int64_t date = **d.driverDateUnixMs;
            b.add(L"gpu.driver_date", Value{dateText(date)}, kSrcSetupApi);
            if (date <= nowMs) b.add(fact::kGpuDriverAgeDays, Value{(nowMs - date) / kDayMs}, kSrcSetupApi, L"days");
        } else {
            b.add(fact::kGpuDriverAgeDays, Value{Unavailable{d.driverDateUnixMs->error()}}, kSrcSetupApi, L"days");
        }
    }
    if (d.busNumber) b.add(L"gpu.pci_bus", Value{std::int64_t{*d.busNumber}}, kSrcSetupApi);
}

// PCIe link: the device properties cover every vendor; NVML fills in when they are absent.
void addPcie(Builder& b, const DisplayDevice* d, const NvmlDeviceReading* n) {
    auto speed = [&](const wchar_t* key, const Result<std::uint32_t>& r, const wchar_t* src) {
        if (r) b.add(key, Value{pcieGenerationName(*r)}, src);
        else b.add(key, Value{Unavailable{r.error()}}, src);
    };
    if (d && d->linkWidth && d->maxLinkWidth) {
        b.add(fact::kGpuPcieWidth, *d->linkWidth, kSrcSetupApi);
        b.add(fact::kGpuPcieMaxWidth, *d->maxLinkWidth, kSrcSetupApi);
    } else if (n) {
        b.add(fact::kGpuPcieWidth, n->pcieWidth, kSrcNvml);
        b.add(fact::kGpuPcieMaxWidth, n->pcieMaxWidth, kSrcNvml);
    }
    if (d && d->linkSpeed) speed(L"gpu.pcie_link_speed", *d->linkSpeed, kSrcSetupApi);
    else if (n) speed(L"gpu.pcie_link_speed", n->pcieGen, kSrcNvml);
    if (d && d->maxLinkSpeed) speed(L"gpu.pcie_max_link_speed", *d->maxLinkSpeed, kSrcSetupApi);
    else if (n) speed(L"gpu.pcie_max_link_speed", n->pcieMaxGen, kSrcNvml);
}

void addNvml(Builder& b, const NvmlSnapshot& s, const NvmlDeviceReading& n) {
    b.add(L"gpu.sensors", Value{std::wstring(L"NVIDIA NVML")}, kSrcNvml);
    if (s.driverVersion) b.add(L"gpu.nvidia_driver_version", Value{*s.driverVersion}, kSrcNvml);
    b.add(fact::kGpuTemperatureC, n.temperatureC, kSrcNvml, L"\u00b0C");
    b.add(fact::kGpuSlowdownTempC, n.slowdownC, kSrcNvml, L"\u00b0C");
    b.add(fact::kGpuShutdownTempC, n.shutdownC, kSrcNvml, L"\u00b0C");
    b.add(fact::kGpuMaxOperatingTempC, n.gpuMaxC, kSrcNvml, L"\u00b0C");
    b.add(L"gpu.fan_percent", n.fanPercent, kSrcNvml, L"%");
    b.add(L"gpu.clock_graphics_mhz", n.graphicsMhz, kSrcNvml, L"MHz");
    b.add(L"gpu.clock_graphics_max_mhz", n.maxGraphicsMhz, kSrcNvml, L"MHz");
    b.add(L"gpu.clock_memory_mhz", n.memoryMhz, kSrcNvml, L"MHz");
    b.add(L"gpu.clock_memory_max_mhz", n.maxMemoryMhz, kSrcNvml, L"MHz");
    auto watts = [&](const wchar_t* key, const Result<std::uint32_t>& mw) {
        if (mw) b.add(key, Value{std::round(*mw / 100.0) / 10.0}, kSrcNvml, L"W");
        else b.add(key, Value{Unavailable{mw.error()}}, kSrcNvml, L"W");
    };
    watts(L"gpu.power_w", n.powerMw);
    watts(L"gpu.power_limit_w", n.powerLimitMw);
    b.add(L"gpu.utilization_percent", n.gpuUtilPercent, kSrcNvml, L"%");
    b.add(L"gpu.memory_controller_utilization_percent", n.memoryUtilPercent, kSrcNvml, L"%");
    if (n.memory) {
        b.add(L"gpu.nvml_memory_total_mb", Value{mib(n.memory->totalBytes)}, kSrcNvml, L"MB");
        b.add(L"gpu.nvml_memory_used_mb", Value{mib(n.memory->usedBytes)}, kSrcNvml, L"MB");
    }
    if (n.pstate) b.add(L"gpu.performance_state", Value{L"P" + std::to_wstring(*n.pstate)}, kSrcNvml);
    if (n.clocksEventReasons) {
        b.add(fact::kGpuClocksEventReasons, Value{static_cast<std::int64_t>(*n.clocksEventReasons)}, kSrcNvml);
        const auto names = clocksEventReasonNames(*n.clocksEventReasons);
        b.add(L"gpu.clocks_event_reasons_text", Value{names.empty() ? std::wstring(L"None (running at full clocks)") : join(names, L", ")},
              kSrcNvml);
    } else {
        b.add(fact::kGpuClocksEventReasons, Value{Unavailable{n.clocksEventReasons.error()}}, kSrcNvml);
    }
    if (n.eccEnabled) {
        b.add(fact::kGpuEccEnabled, Value{*n.eccEnabled}, kSrcNvml);
        if (*n.eccEnabled) {
            b.add(fact::kGpuEccUncorrectedAggregate, n.eccUncorrectedAggregate, kSrcNvml);
            b.add(fact::kGpuEccUncorrectedVolatile, n.eccUncorrectedVolatile, kSrcNvml);
            b.add(fact::kGpuEccCorrectedAggregate, n.eccCorrectedAggregate, kSrcNvml);
            b.add(L"gpu.ecc_corrected_volatile", n.eccCorrectedVolatile, kSrcNvml);
        }
    } else {
        b.add(L"gpu.ecc", Value{n.eccEnabled.error()}, kSrcNvml);  // Display only: most GeForce cards have no ECC.
    }
}

// Why there are no sensor readings for this adapter.
std::wstring noSensorsReason(std::uint32_t vendor, const GpuInputs& in) {
    if (vendor == kVendorNvidia) {
        if (!in.nvml) return L"NVML was not queried";
        if (!*in.nvml) return in.nvml->error();
        if ((*in.nvml)->error) return *(*in.nvml)->error;
        return L"NVML did not list this GPU";
    }
    if (vendor == kVendorAmd || vendor == kVendorAmdAlt)
        return in.amdSensorsNote.empty() ? std::wstring(L"AMD sensors are not read") : in.amdSensorsNote;
    if (vendor == kVendorIntel)
        return L"Intel graphics expose no temperature or fan sensors through DXGI, and Intel's own control library is not used";
    return L"No sensor interface is known for this GPU vendor";
}

}  // namespace

std::vector<Component> buildGpuComponents(const GpuInputs& in) {
    std::vector<Component> out;
    const std::vector<DisplayDevice> noDevices;
    const std::vector<DisplayDevice>& devices = in.devices ? *in.devices : noDevices;
    std::vector<bool> deviceClaimed(devices.size(), false);
    const NvmlSnapshot* nvml = in.nvml && *in.nvml ? &**in.nvml : nullptr;
    std::vector<bool> nvmlClaimed(nvml ? nvml->devices.size() : 0, false);

    auto newComponent = [&](const std::wstring& name) -> Component& {
        Component c;
        c.id = kGpuIdPrefix + std::to_wstring(out.size());
        c.category = Category::Graphics;
        c.name = name;
        out.push_back(std::move(c));
        return out.back();
    };

    if (in.adapters) {
        struct Shown {
            const DxgiAdapter* adapter;
            std::size_t component;
        };
        std::vector<Shown> shown;
        for (const DxgiAdapter& a : *in.adapters) {
            if (a.software) continue;
            const auto di = matchDevice(a, devices, deviceClaimed);
            // DXGI can list one GPU twice under two LUIDs (seen on a real PC: same name, PCI ids and
            // memory, one display device). When the device properties were read and have no device
            // left for this entry, it is the same hardware as an earlier one: note it there rather
            // than showing a second card without driver, link or sensor data.
            if (!di && in.devices) {
                const Shown* twin = nullptr;
                for (const Shown& s : shown)
                    if (sameHardware(*s.adapter, a)) twin = &s;
                if (twin) {
                    Builder{out[twin->component]}.add(L"gpu.dxgi_other_luid", Value{luidText(a)}, kSrcDxgi);
                    continue;
                }
            }
            shown.push_back({&a, out.size()});
            Builder b{newComponent(a.description)};
            b.add(L"gpu.name", Value{a.description}, kSrcDxgi);
            addDxgi(b, a);
            const DisplayDevice* dev = di ? &devices[*di] : nullptr;
            if (dev) addDevice(b, *dev, in.nowMs);
            else if (!in.devices) b.add(L"gpu.driver_version", Value{Unavailable{in.devices.error()}}, kSrcSetupApi);
            const auto ni = nvml && a.vendorId == kVendorNvidia ? matchNvml(a, dev, *nvml, nvmlClaimed) : std::nullopt;
            const NvmlDeviceReading* n = ni ? &nvml->devices[*ni] : nullptr;
            addPcie(b, dev, n);
            if (n) {
                addNvml(b, *nvml, *n);
            } else {
                const std::wstring why = noSensorsReason(a.vendorId, in);
                b.add(L"gpu.sensors", Value{Unavailable{why}}, L"Vendor library");
                b.add(fact::kGpuTemperatureC, Value{Unavailable{why}}, L"Vendor library", L"\u00b0C");
            }
        }
    } else {
        // No DXGI: still show what the device properties know, and say why the rest is missing.
        for (const DisplayDevice& d : devices) {
            Builder b{newComponent(d.description)};
            b.add(L"gpu.name", Value{d.description}, kSrcSetupApi);
            b.add(L"gpu.dedicated_memory_mb", Value{Unavailable{in.adapters.error()}}, kSrcDxgi, L"MB");
            addDevice(b, d, in.nowMs);
            addPcie(b, &d, nullptr);
        }
    }
    return out;
}

}  // namespace pchc::gpu
