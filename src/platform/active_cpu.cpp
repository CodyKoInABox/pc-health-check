// CPU sustained-load runner: known-answer workload on every logical processor, with clock,
// performance-limit and ACPI thermal-zone sampling and a temperature guard.
#include <objbase.h>
#include <pdh.h>
#include <pdhmsg.h>

#include <atomic>
#include <memory>
#include <vector>

#include "core/active/workload.h"
#include "core/cpu/signals.h"
#include "core/format.h"
#include "core/rules/thresholds.h"
#include "platform/active_common.h"
#include "platform/thread.h"
#include "platform/wmi.h"

namespace pchc::platform {
namespace {

using namespace active_detail;
using active::CpuLoadResult;
using active::TestEnd;

constexpr std::size_t kMaxErrorSamples = 8;

std::wstring pdhText(PDH_STATUS s) {
    return L"performance counter error 0x" + [&] {
        wchar_t buf[16];
        swprintf(buf, 16, L"%08lX", static_cast<unsigned long>(s));
        return std::wstring(buf);
    }();
}

class Counters {
public:
    ~Counters() {
        if (query_) PdhCloseQuery(query_);
    }
    Result<bool> open() {
        if (const PDH_STATUS s = PdhOpenQueryW(nullptr, 0, &query_); s != ERROR_SUCCESS) return Result<bool>::fail(L"PdhOpenQuery: " + pdhText(s));
        perf_ = add(L"\\Processor Information(_Total)\\% Processor Performance");
        limit_ = add(L"\\Processor Information(_Total)\\% Performance Limit");
        freq_ = add(L"\\Processor Information(_Total)\\Processor Frequency");
        busy_ = add(L"\\Processor Information(_Total)\\% Processor Time");
        PdhCollectQueryData(query_);  // Rate counters need a baseline.
        return true;
    }
    // One sample since the previous call.
    active::LoadSample sample(double seconds) {
        active::LoadSample s;
        s.seconds = seconds;
        if (const PDH_STATUS st = PdhCollectQueryData(query_); st != ERROR_SUCCESS) {
            s.effectiveMHz = s.limitPct = s.busyPct = Result<double>::fail(L"PdhCollectQueryData: " + pdhText(st));
            return s;
        }
        const Result<double> perf = read(perf_), freq = read(freq_);
        if (perf && freq) s.effectiveMHz = *freq * *perf / 100.0;
        else s.effectiveMHz = Result<double>::fail(perf ? freq.error() : perf.error());
        s.limitPct = read(limit_);
        s.busyPct = read(busy_);
        return s;
    }

private:
    Result<PDH_HCOUNTER> add(const wchar_t* path) {
        PDH_HCOUNTER c = nullptr;
        if (const PDH_STATUS s = PdhAddEnglishCounterW(query_, path, 0, &c); s != ERROR_SUCCESS)
            return Result<PDH_HCOUNTER>::fail(std::wstring(L"counter not available (") + pdhText(s) + L")");
        return c;
    }
    static Result<double> read(const Result<PDH_HCOUNTER>& c) {
        if (!c) return Result<double>::fail(c.error());
        PDH_FMT_COUNTERVALUE v{};
        const PDH_STATUS s = PdhGetFormattedCounterValue(*c, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, nullptr, &v);
        if (s != ERROR_SUCCESS) return Result<double>::fail(pdhText(s));
        if (v.CStatus != PDH_CSTATUS_VALID_DATA && v.CStatus != PDH_CSTATUS_NEW_DATA) return Result<double>::fail(pdhText(static_cast<PDH_STATUS>(v.CStatus)));
        return v.doubleValue;
    }

    PDH_HQUERY query_ = nullptr;
    Result<PDH_HCOUNTER> perf_, limit_, freq_, busy_;
};

struct ZoneReading {
    Result<double> hottestC;
    std::vector<double> criticalTripsC;
};

class Zones {
public:
    Zones() : wmi_(WmiConnection::connect(L"ROOT\\WMI")) {}
    ZoneReading read() {
        ZoneReading z;
        if (!wmi_) {
            z.hottestC = Result<double>::fail(L"ACPI thermal zones: " + wmi_.error());
            return z;
        }
        WmiQueryOptions options;
        options.maxRows = 64;
        options.timeoutMs = 3000;
        auto rows = wmi_->query(L"SELECT CurrentTemperature, CriticalTripPoint FROM MSAcpi_ThermalZoneTemperature", options);
        if (!rows) {
            z.hottestC = Result<double>::fail(L"ACPI thermal zones: " + rows.error());
            return z;
        }
        double hottest = -1e9;
        std::wstring why = L"no ACPI thermal zone reports a temperature";
        for (const WmiRow& row : rows->rows) {
            if (const Value* t = row.find(L"CurrentTemperature"); t && std::holds_alternative<std::int64_t>(*t)) {
                const auto c = cpu::acpiZoneCelsius(std::get<std::int64_t>(*t));
                if (c) hottest = std::max(hottest, *c);
                else why = c.error();
            }
            if (const Value* t = row.find(L"CriticalTripPoint"); t && std::holds_alternative<std::int64_t>(*t))
                z.criticalTripsC.push_back(static_cast<double>(std::get<std::int64_t>(*t)) / 10.0 - 273.15);
        }
        z.hottestC = hottest > -1e8 ? Result<double>(hottest) : Result<double>::fail(why);
        return z;
    }

private:
    Result<WmiConnection> wmi_;
};

struct Shared {
    std::atomic<bool> stop{false};
    std::atomic<std::uint64_t> units{0};
    std::atomic<std::uint64_t> errors{0};
    SrwLock lock;
    std::vector<std::wstring> samples;
};

void worker(Shared& shared, unsigned index, unsigned count) {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);  // Keep the UI responsive.
    for (std::uint32_t k = 0; !shared.stop.load(std::memory_order_relaxed); ++k) {
        const std::uint32_t seed = (index + k * count) % active::kWorkSeedCount;
        const active::WorkAnswer got = active::computeWorkUnit(seed);
        if (got != active::knownAnswer(seed)) {
            shared.errors.fetch_add(1, std::memory_order_relaxed);
            ScopedLock lock(shared.lock);
            if (shared.samples.size() < kMaxErrorSamples)
                shared.samples.push_back(L"logical processor worker " + std::to_wstring(index) + L", " + active::describeWorkMismatch(seed, got));
        }
        shared.units.fetch_add(1, std::memory_order_relaxed);
    }
}

// Spreads worker i over processor groups on machines with more than 64 logical processors.
void placeInGroup(unsigned index) {
    const WORD groups = GetActiveProcessorGroupCount();
    if (groups <= 1) return;
    unsigned remaining = index;
    for (WORD g = 0; g < groups; ++g) {
        const DWORD n = GetActiveProcessorCount(g);
        if (remaining < n) {
            GROUP_AFFINITY a{};
            a.Group = g;
            a.Mask = n >= sizeof(KAFFINITY) * 8 ? ~KAFFINITY{0} : ((KAFFINITY{1} << n) - 1);
            SetThreadGroupAffinity(GetCurrentThread(), &a, nullptr);
            return;
        }
        remaining -= n;
    }
}

std::wstring maybe(const Result<double>& v, int decimals, const wchar_t* unit) {
    return v ? formatDecimal(*v, decimals) + unit : std::wstring(L"n/a");
}

}  // namespace

unsigned logicalProcessorCount() {
    const DWORD n = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return n ? static_cast<unsigned>(std::min<DWORD>(n, 1024)) : 1u;
}

CpuLoadResult runCpuLoad(double seconds, const TestHooks& hooks) {
    CpuLoadResult r;
    r.plannedSeconds = active::clampCpuSeconds(seconds);
    r.threads = logicalProcessorCount();
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    report(hooks, 0, L"Reading sensors...");
    Zones zones;
    const ZoneReading first = zones.read();
    r.zoneLimitC = active::zoneAbortLimitC(first.criticalTripsC);
    for (double t : first.criticalTripsC)
        if (t >= rules::threshold::kActiveZoneTripPlausibleMinC && t <= rules::threshold::kActiveZoneTripPlausibleMaxC) r.zoneTripKnown = true;
    say(hooks, first.hottestC ? L"Thermal zones: hottest " + formatDecimal(*first.hottestC, 1) + L" \u00b0C now; the load stops at " +
                                    formatDecimal(r.zoneLimitC, 1) + L" \u00b0C."
                              : L"Thermal zones: " + first.hottestC.error() + L". No temperature guard is possible; watch the "
                                                                              L"computer and cancel if it gets too hot.");
    say(hooks, L"The CPU's own (die) temperature cannot be read without a kernel driver; this tool never installs one.");

    Counters counters;
    const Result<bool> opened = counters.open();
    if (!opened) say(hooks, L"Clock sampling unavailable: " + opened.error());
    if (opened && napOrCancel(1000, hooks)) {
        const active::LoadSample idle = counters.sample(0);
        r.idleMHz = idle.effectiveMHz;
    } else {
        r.idleMHz = Result<double>::fail(opened ? L"cancelled before the first sample" : opened.error());
    }
    if (isCancelled(hooks)) {
        r.end = TestEnd::Cancelled;
        if (SUCCEEDED(com)) CoUninitialize();
        return r;
    }

    Shared shared;
    std::vector<std::unique_ptr<Thread>> workers;
    for (unsigned i = 0; i < r.threads; ++i) {
        auto t = std::make_unique<Thread>();
        if (!t->start([&shared, i, n = r.threads] {
                placeInGroup(i);
                worker(shared, i, n);
            }))
            break;
        workers.push_back(std::move(t));
    }
    r.threads = static_cast<unsigned>(workers.size());
    if (workers.empty()) {
        r.end = TestEnd::Failed;
        r.failure = L"could not start worker threads";
        if (SUCCEEDED(com)) CoUninitialize();
        return r;
    }
    say(hooks, L"Load started on " + std::to_wstring(r.threads) + L" logical processors for " + formatDecimal(r.plannedSeconds, 0) + L" s.");

    const Stopwatch clock;
    r.end = TestEnd::Completed;
    Result<double> lastZone = first.hottestC;
    std::uint64_t reportedErrors = 0;
    for (unsigned tick = 1;; ++tick) {
        // Wait for the next whole second, noticing a cancel within 50 ms.
        bool stop = false;
        while (clock.seconds() < tick) {
            if (isCancelled(hooks)) {
                r.end = TestEnd::Cancelled;
                stop = true;
                break;
            }
            Sleep(50);
        }
        if (stop) break;
        const double t = clock.seconds();
        active::LoadSample s;
        if (opened) {
            s = counters.sample(t);
        } else {
            s.seconds = t;
            s.effectiveMHz = s.limitPct = s.busyPct = Result<double>::fail(opened.error());
        }
        if (tick % 5 == 0) lastZone = zones.read().hottestC;
        s.zoneC = lastZone;
        r.samples.push_back(s);

        const std::uint64_t errors = shared.errors.load();
        if (errors != reportedErrors) {
            ScopedLock lock(shared.lock);
            for (std::size_t i = reportedErrors; i < shared.samples.size() && i < errors; ++i) say(hooks, L"COMPUTATION ERROR: " + shared.samples[i]);
            reportedErrors = errors;
        }
        const std::wstring status = L"CPU load: " + std::to_wstring(static_cast<int>(t)) + L" of " +
                                    std::to_wstring(static_cast<int>(r.plannedSeconds)) + L" s, clock " + maybe(s.effectiveMHz, 0, L" MHz") +
                                    L", limit " + maybe(s.limitPct, 0, L" %") + L", zone " + maybe(s.zoneC, 1, L" \u00b0C");
        report(hooks, t / r.plannedSeconds, status);
        if (tick % 5 == 0)
            say(hooks, std::to_wstring(static_cast<int>(t)) + L" s: clock " + maybe(s.effectiveMHz, 0, L" MHz") + L", performance limit " +
                           maybe(s.limitPct, 0, L" %") + L", busy " + maybe(s.busyPct, 0, L" %") + L", zone " + maybe(s.zoneC, 1, L" \u00b0C") +
                           L", " + std::to_wstring(shared.units.load()) + L" units checked, " + std::to_wstring(errors) + L" wrong");
        if (s.zoneC && *s.zoneC >= r.zoneLimitC) {
            r.end = TestEnd::TemperatureLimit;
            say(hooks, L"Stopping: a thermal zone reached " + formatDecimal(*s.zoneC, 1) + L" \u00b0C (limit " + formatDecimal(r.zoneLimitC, 1) + L" \u00b0C).");
            break;
        }
        if (t >= r.plannedSeconds) break;
        if (t >= active::kCpuMaxSeconds) {
            r.end = TestEnd::TimeLimit;
            break;
        }
    }
    shared.stop = true;
    for (auto& w : workers) w->join();
    r.elapsedSeconds = clock.seconds();
    r.unitsVerified = shared.units.load();
    r.errors = shared.errors.load();
    r.errorSamples = shared.samples;
    say(hooks, L"Load stopped (" + std::wstring(active::endText(r.end)) + L"): " + std::to_wstring(r.unitsVerified) + L" work units checked, " +
                   std::to_wstring(r.errors) + L" wrong.");
    report(hooks, 1, L"CPU load finished.");
    if (SUCCEEDED(com)) CoUninitialize();
    return r;
}

}  // namespace pchc::platform
