#include "core/gpu/nvml_reader.h"
#include "fake_nvml.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::gpu;
namespace fake = pchc::test::fakenvml;

TEST_CASE("nvml: a GeForce card reads fully, ECC is not supported, NVML is shut down") {
    fake::reset();
    const NvmlSnapshot s = readNvml(fake::table());
    CHECK(!s.error);
    CHECK(s.driverVersion.ok() && *s.driverVersion == L"566.36");
    CHECK(s.devices.size() == 1);
    if (s.devices.empty()) return;
    const NvmlDeviceReading& g = s.devices[0];
    CHECK(g.name.ok() && *g.name == L"NVIDIA GeForce RTX 3060");
    CHECK(g.pci.ok() && g.pci->vendorId == 0x10DE && g.pci->deviceId == 0x2503 && g.pci->subsystemId == 0x397D1462);
    CHECK(g.pci.ok() && g.pci->bus == 1 && g.pci->busId == L"00000000:01:00.0");
    CHECK(*g.temperatureC == 54u && *g.slowdownC == 95u && *g.shutdownC == 98u && *g.gpuMaxC == 93u);
    CHECK(*g.fanPercent == 37u && *g.graphicsMhz == 1777u && *g.maxMemoryMhz == 7501u);
    CHECK(*g.powerMw == 98'250u && *g.powerLimitMw == 170'000u);
    CHECK(*g.clocksEventReasons == nvml::kReasonSwPowerCap);
    CHECK(*g.pcieWidth == 16u && *g.pcieMaxGen == 4u);
    CHECK(*g.gpuUtilPercent == 3u && g.memory->totalBytes == (12ull << 30) && *g.pstate == 8u);
    CHECK(!g.eccEnabled.ok() && g.eccEnabled.error() == L"Not supported by this GPU or driver (NVML)");
    CHECK(!g.eccUncorrectedAggregate.ok());  // Not asked when ECC is unavailable.
    CHECK(fake::state().initCalls == 1 && fake::state().shutdownCalls == 1);
}

TEST_CASE("nvml: ECC counters are read only when ECC is on") {
    fake::reset();
    fake::Gpu& g = fake::state().gpus[0];
    g.eccMode = nvml::kSuccess;
    g.eccCurrent = nvml::kFeatureEnabled;
    g.eccCounts[nvml::kMemoryErrorUncorrected][nvml::kAggregateEcc] = 2;
    g.eccCounts[nvml::kMemoryErrorCorrected][nvml::kVolatileEcc] = 17;
    const NvmlSnapshot s = readNvml(fake::table());
    const NvmlDeviceReading& d = s.devices.at(0);
    CHECK(d.eccEnabled.ok() && *d.eccEnabled);
    CHECK(*d.eccUncorrectedAggregate == 2u && *d.eccCorrectedVolatile == 17u && *d.eccUncorrectedVolatile == 0u);
}

TEST_CASE("nvml: unsupported values and missing entry points become reasons") {
    fake::reset();
    fake::Gpu& g = fake::state().gpus[0];
    g.fanResult = nvml::kErrorNotSupported;  // Passively cooled / laptop GPU.
    g.thresholds.erase(nvml::kThresholdSlowdown);
    nvml::Functions f = fake::table();
    f.deviceGetPowerUsage = nullptr;
    f.deviceGetCurrentClocksEventReasons = nullptr;  // Old driver: only the throttle spelling...
    f.deviceGetCurrentClocksThrottleReasons = [](nvml::Device, unsigned long long* v) {
        *v = nvml::kReasonHwThermalSlowdown;
        return nvml::kSuccess;
    };
    const NvmlDeviceReading d = readNvml(f).devices.at(0);
    CHECK(!d.fanPercent.ok() && d.fanPercent.error().find(L"Not supported") == 0);
    CHECK(!d.slowdownC.ok() && d.shutdownC.ok());
    CHECK(!d.powerMw.ok() && d.powerMw.error() == L"This driver's NVML has no nvmlDeviceGetPowerUsage");
    CHECK(d.clocksEventReasons.ok() && *d.clocksEventReasons == nvml::kReasonHwThermalSlowdown);
}

TEST_CASE("nvml: a failed start reads nothing and does not shut down") {
    fake::reset();
    fake::state().initResult = nvml::kErrorDriverNotLoaded;
    const NvmlSnapshot s = readNvml(fake::table());
    CHECK(s.error && *s.error == L"NVML could not start: The NVIDIA driver is not running");
    CHECK(s.devices.empty() && fake::state().shutdownCalls == 0);

    fake::reset();
    fake::state().initResult = 1234;
    CHECK(*readNvml(fake::table()).error == L"NVML could not start: NVML error 1234: Unknown Error");

    nvml::Functions none;
    CHECK(readNvml(none).error.has_value());
}

TEST_CASE("nvml: two GPUs, and clocks event reason names") {
    fake::reset();
    fake::Gpu second;
    second.bus = 2;
    second.name = "NVIDIA RTX A2000";
    fake::state().gpus[1] = second;
    const NvmlSnapshot s = readNvml(fake::table());
    CHECK(s.devices.size() == 2 && s.devices[1].pci->bus == 2u && *s.devices[1].name == L"NVIDIA RTX A2000");

    const auto names = clocksEventReasonNames(nvml::kReasonGpuIdle | nvml::kReasonHwThermalSlowdown | 0x10000);
    CHECK(names.size() == 3);
    CHECK(names[0] == L"GPU idle" && names[1] == L"hardware thermal slowdown" && names[2] == L"other (0x10000)");
    CHECK(clocksEventReasonNames(0).empty());
}
