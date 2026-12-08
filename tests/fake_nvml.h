// A fake NVML: a function table whose entries read from one global state, so tests can
// script what a driver would answer (values, NOT_SUPPORTED, missing entry points).
#pragma once

#include <cstring>
#include <map>
#include <string>

#include "core/gpu/nvml_api.h"

namespace pchc::test::fakenvml {

namespace n = pchc::gpu::nvml;

struct Gpu {
    std::string name = "NVIDIA GeForce RTX 3060";
    unsigned pciDeviceId = 0x250310DE, subsys = 0x397D1462, bus = 1;
    std::map<int, unsigned> temps{{n::kTemperatureGpu, 54}};
    std::map<int, unsigned> thresholds{{n::kThresholdShutdown, 98}, {n::kThresholdSlowdown, 95}, {n::kThresholdGpuMax, 93}};
    unsigned fan = 37;
    std::map<int, unsigned> clocks{{n::kClockGraphics, 1777}, {n::kClockMem, 7500}};
    std::map<int, unsigned> maxClocks{{n::kClockGraphics, 2100}, {n::kClockMem, 7501}};
    unsigned powerMw = 98'250, limitMw = 170'000;
    unsigned long long reasons = n::kReasonSwPowerCap;
    unsigned width = 16, maxWidth = 16, gen = 4, maxGen = 4;
    n::Return eccMode = n::kErrorNotSupported;
    int eccCurrent = n::kFeatureDisabled;
    unsigned long long eccCounts[2][2] = {{0, 0}, {0, 0}};  // [type][counter]
    n::Return fanResult = n::kSuccess;
};

struct State {
    n::Return initResult = n::kSuccess;
    int initCalls = 0, shutdownCalls = 0;
    std::map<int, Gpu> gpus{{0, Gpu{}}};
};

inline State& state() {
    static State s;
    return s;
}
inline Gpu& gpu(n::Device d) { return state().gpus[static_cast<int>(reinterpret_cast<std::intptr_t>(d)) - 1]; }

inline n::Functions table() {
    n::Functions f;
    f.init = [] { ++state().initCalls; return state().initResult; };
    f.shutdown = [] { ++state().shutdownCalls; return n::kSuccess; };
    f.errorString = [](n::Return) -> const char* { return "Unknown Error"; };
    f.systemGetDriverVersion = [](char* b, unsigned size) {
        std::strncpy(b, "566.36", size);
        return n::kSuccess;
    };
    f.deviceGetCount = [](unsigned* c) { *c = static_cast<unsigned>(state().gpus.size()); return n::kSuccess; };
    f.deviceGetHandleByIndex = [](unsigned i, n::Device* d) {
        *d = reinterpret_cast<n::Device>(static_cast<std::intptr_t>(i) + 1);
        return n::kSuccess;
    };
    f.deviceGetName = [](n::Device d, char* b, unsigned size) {
        std::strncpy(b, gpu(d).name.c_str(), size);
        return n::kSuccess;
    };
    f.deviceGetPciInfo = [](n::Device d, n::PciInfo* p) {
        std::memset(p, 0, sizeof *p);
        p->pciDeviceId = gpu(d).pciDeviceId;
        p->pciSubSystemId = gpu(d).subsys;
        p->bus = gpu(d).bus;
        std::strncpy(p->busId, "00000000:01:00.0", sizeof p->busId);
        return n::kSuccess;
    };
    f.deviceGetTemperature = [](n::Device d, int s, unsigned* v) {
        auto& m = gpu(d).temps;
        if (!m.count(s)) return n::kErrorNotSupported;
        *v = m[s];
        return n::kSuccess;
    };
    f.deviceGetTemperatureThreshold = [](n::Device d, int t, unsigned* v) {
        auto& m = gpu(d).thresholds;
        if (!m.count(t)) return n::kErrorNotSupported;
        *v = m[t];
        return n::kSuccess;
    };
    f.deviceGetFanSpeed = [](n::Device d, unsigned* v) { *v = gpu(d).fan; return gpu(d).fanResult; };
    f.deviceGetClockInfo = [](n::Device d, int t, unsigned* v) {
        auto& m = gpu(d).clocks;
        if (!m.count(t)) return n::kErrorNotSupported;
        *v = m[t];
        return n::kSuccess;
    };
    f.deviceGetMaxClockInfo = [](n::Device d, int t, unsigned* v) {
        auto& m = gpu(d).maxClocks;
        if (!m.count(t)) return n::kErrorNotSupported;
        *v = m[t];
        return n::kSuccess;
    };
    f.deviceGetPowerUsage = [](n::Device d, unsigned* v) { *v = gpu(d).powerMw; return n::kSuccess; };
    f.deviceGetEnforcedPowerLimit = [](n::Device d, unsigned* v) { *v = gpu(d).limitMw; return n::kSuccess; };
    f.deviceGetCurrentClocksEventReasons = [](n::Device d, unsigned long long* v) { *v = gpu(d).reasons; return n::kSuccess; };
    f.deviceGetCurrPcieLinkWidth = [](n::Device d, unsigned* v) { *v = gpu(d).width; return n::kSuccess; };
    f.deviceGetMaxPcieLinkWidth = [](n::Device d, unsigned* v) { *v = gpu(d).maxWidth; return n::kSuccess; };
    f.deviceGetCurrPcieLinkGeneration = [](n::Device d, unsigned* v) { *v = gpu(d).gen; return n::kSuccess; };
    f.deviceGetMaxPcieLinkGeneration = [](n::Device d, unsigned* v) { *v = gpu(d).maxGen; return n::kSuccess; };
    f.deviceGetUtilizationRates = [](n::Device, n::Utilization* u) { u->gpu = 3; u->memory = 1; return n::kSuccess; };
    f.deviceGetMemoryInfo = [](n::Device, n::Memory* m) {
        m->total = 12ull << 30;
        m->used = 1ull << 30;
        m->free = m->total - m->used;
        return n::kSuccess;
    };
    f.deviceGetPerformanceState = [](n::Device, int* p) { *p = 8; return n::kSuccess; };
    f.deviceGetEccMode = [](n::Device d, int* c, int* p) {
        *c = gpu(d).eccCurrent;
        *p = gpu(d).eccCurrent;
        return gpu(d).eccMode;
    };
    f.deviceGetTotalEccErrors = [](n::Device d, int type, int counter, unsigned long long* v) {
        *v = gpu(d).eccCounts[type][counter];
        return n::kSuccess;
    };
    return f;
}

inline void reset() { state() = State{}; }

}  // namespace pchc::test::fakenvml
