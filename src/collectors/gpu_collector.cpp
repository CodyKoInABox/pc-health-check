#include "collectors/gpu_collector.h"

#include <windows.h>

#include <cwctype>

#include "core/gpu/gpu_report.h"
#include "core/gpu/pci.h"
#include "core/text.h"
#include "platform/display_devices.h"
#include "platform/dll.h"
#include "platform/dxgi_adapters.h"
#include "platform/nvml.h"

namespace pchc {
namespace {

std::int64_t nowUnixMs() {
    FILETIME ft{};
    GetSystemTimeAsFileTime(&ft);
    const std::uint64_t ticks = (std::uint64_t{ft.dwHighDateTime} << 32) | ft.dwLowDateTime;
    return static_cast<std::int64_t>((ticks - 116444736000000000ull) / 10000);
}

bool hasVendor(const gpu::GpuInputs& in, std::uint32_t a, std::uint32_t b = 0) {
    auto is = [&](std::uint32_t v) { return v == a || (b != 0 && v == b); };
    if (in.adapters)
        for (const gpu::DxgiAdapter& x : *in.adapters)
            if (!x.software && is(x.vendorId)) return true;
    if (in.devices)
        for (const gpu::DisplayDevice& d : *in.devices)
            if (auto ids = gpu::parsePciHardwareId(d.hardwareId); ids && is(ids->vendorId)) return true;
    return false;
}

std::wstring amdSensorsNote() {
    // ADLX/ADL sensor reading is not implemented; say whether AMD's library is even there.
    auto adl = platform::DynamicLibrary::loadSystem(L"atiadlxx.dll");
    if (adl)
        return L"AMD's driver library is installed, but reading AMD GPU sensors (ADLX/ADL) is not supported by "
               L"this version yet";
    return L"AMD's driver library (atiadlxx.dll) was not found, so GPU sensors cannot be read: " + adl.error();
}

class GpuCollector final : public Collector {
public:
    const CollectorInfo& info() const noexcept override {
        static constexpr CollectorInfo kInfo{L"gpu.adapters", L"Graphics adapters (DXGI, driver, PCIe, NVML)",
                                             Category::Graphics, Access::User, Intensity::Passive, 2};
        return kInfo;
    }

    void collect(const CollectContext& ctx, CollectorOutput& out) override {
        gpu::GpuInputs in;
        in.nowMs = nowUnixMs();
        ctx.step(L"Listing graphics adapters", 0.0);
        in.adapters = platform::listDxgiAdapters();
        ctx.step(L"Reading display drivers and PCIe links", 0.3);
        in.devices = platform::listDisplayDevices();
        if (ctx.cancelled()) {
            out.outcome = RunOutcome::Cancelled;
            return;
        }
        if (hasVendor(in, gpu::kVendorNvidia)) {
            ctx.step(L"Reading NVIDIA sensors (NVML)", 0.5);
            in.nvml = platform::readNvidiaGpus();
        }
        if (hasVendor(in, gpu::kVendorAmd, gpu::kVendorAmdAlt)) in.amdSensorsNote = amdSensorsNote();

        out.components = gpu::buildGpuComponents(in);

        std::vector<std::wstring> gaps;
        if (!in.adapters) gaps.push_back(L"DXGI could not list the adapters (" + in.adapters.error() + L")");
        if (!in.devices) gaps.push_back(L"the display devices could not be read (" + in.devices.error() + L")");
        if (in.nvml && !*in.nvml) gaps.push_back(L"NVIDIA sensors unavailable (" + in.nvml->error() + L")");
        else if (in.nvml && (*in.nvml)->error) gaps.push_back(L"NVML did not start (" + *(*in.nvml)->error + L")");
        if (!gaps.empty()) {
            out.outcome = (!in.adapters && !in.devices) ? RunOutcome::Failed : RunOutcome::Partial;
            std::wstring msg = join(gaps, L"; ");
            msg[0] = static_cast<wchar_t>(towupper(msg[0]));
            out.message = msg + L".";
        }
    }
};

}  // namespace

std::unique_ptr<Collector> createGpuCollector() { return std::make_unique<GpuCollector>(); }

}  // namespace pchc
