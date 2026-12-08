#include "core/rules/gpu.h"

#include <algorithm>
#include <cstdint>

#include "core/gpu/nvml_api.h"
#include "core/gpu/nvml_reader.h"
#include "core/rules/thresholds.h"
#include "core/text.h"

namespace pchc::rules {
namespace {

namespace nv = gpu::nvml;
constexpr Category Gr = Category::Graphics;

constexpr RuleInfo kRules[] = {
    {L"gpu.temperature", Gr, L"Graphics card temperature",
     L"gpu.temperature_c, gpu.temperature_slowdown_c, gpu.temperature_shutdown_c, gpu.temperature_max_operating_c",
     L">= vendor slowdown or shutdown limit = confirmed; >= vendor max operating temperature = possible",
     L"Limits reported by the GPU itself (NVML temperature thresholds); no built-in numbers"},
    {L"gpu.throttling", Gr, L"Graphics card clock limits (throttling)", L"gpu.clocks_event_reasons",
     L"Thermal or hardware slowdown active = possible; power limit only = info",
     L"NVML clocks event reasons reported by the driver at the time of the check"},
    {L"gpu.ecc-errors", Gr, L"Graphics memory ECC errors",
     L"gpu.ecc_enabled, gpu.ecc_uncorrected_aggregate, gpu.ecc_uncorrected_volatile, gpu.ecc_corrected_aggregate",
     L"Uncorrected > 0 = confirmed; corrected > 0 = info", L"NVML ECC counters (only on GPUs with ECC enabled)"},
    {L"gpu.driver-age", Gr, L"Graphics driver age", L"gpu.driver_age_days", L">= 2 years old = possible",
     L"Driver package date from the device properties; age limit is a heuristic"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

void temperature(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"gpu.temperature");
    const auto t = f.number(fact::kGpuTemperatureC);
    if (noteUnavailable(t, r, c, L"the graphics card temperature", out) || !t.present()) return;
    const auto slowdown = f.number(fact::kGpuSlowdownTempC);
    const auto shutdown = f.number(fact::kGpuShutdownTempC);
    const auto maxOp = f.number(fact::kGpuMaxOperatingTempC);
    FindingParts p;
    p.evidence = evidenceFrom({t.property, slowdown.property, shutdown.property, maxOp.property});
    const std::wstring now = num(t.value) + L" \u00b0C";
    if ((shutdown.present() && t.value >= shutdown.value) || (slowdown.present() && t.value >= slowdown.value)) {
        p.status = Status::Confirmed;
        p.tags = TagSet{Tag::Bottleneck};
        const bool atShutdown = shutdown.present() && t.value >= shutdown.value;
        p.title = L"The graphics card is at " + now + L", at or above its " +
                  (atShutdown ? L"shutdown limit (" + num(shutdown.value) : L"slowdown limit (" + num(slowdown.value)) + L" \u00b0C)";
        p.explanation = L"The card's own limit says it must slow down (or switch off) at this temperature, so it is "
                        L"overheating. Games and other GPU work run slower, and crashes can follow.";
        p.recommendation = L"Clean the card's fans and heatsink, improve case airflow, and check that the card's fans spin.";
    } else if (maxOp.present() && t.value >= maxOp.value) {
        p.status = Status::Possible;
        p.title = L"The graphics card is at " + now + L", above its rated operating maximum (" + num(maxOp.value) + L" \u00b0C)";
        p.explanation = L"The card reports this as its maximum operating temperature; it is not slowing down yet, "
                        L"but there is little headroom left.";
        p.recommendation = L"Check the card's cooling and case airflow.";
    } else if (slowdown.present() || shutdown.present() || maxOp.present()) {
        p.status = Status::Ok;
        const double limit = slowdown.present() ? slowdown.value : maxOp.present() ? maxOp.value : shutdown.value;
        p.title = L"The graphics card is at " + now + L", below its own limit (" + num(limit) + L" \u00b0C)";
        p.explanation = L"Compared with the limits the card itself reports. This is one reading from the moment of the check.";
    } else {
        p.status = Status::Info;
        p.title = L"The graphics card is at " + now;
        p.explanation = L"The card reports no temperature limits, so this check does not judge the value.";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void throttling(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"gpu.throttling");
    const auto reasons = f.number(fact::kGpuClocksEventReasons);
    if (noteUnavailable(reasons, r, c, L"the graphics card clock limits", out) || !reasons.present()) return;
    const auto mask = static_cast<std::uint64_t>(reasons.value);
    FindingParts p;
    p.evidence = evidenceFrom({reasons.property});
    const std::wstring names = join(gpu::clocksEventReasonNames(mask), L", ");
    if (!names.empty()) p.evidence.push_back({L"NVIDIA NVML", L"Active reasons: " + names});
    constexpr std::uint64_t kThermal = nv::kReasonHwThermalSlowdown | nv::kReasonSwThermalSlowdown;
    constexpr std::uint64_t kHardware = nv::kReasonHwSlowdown | nv::kReasonHwPowerBrakeSlowdown;
    if (mask & (kThermal | kHardware)) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Bottleneck};
        p.title = (mask & kThermal) ? L"The graphics card was slowing itself down because of heat"
                                    : L"The graphics card was held back by a hardware slowdown signal";
        p.explanation = L"The driver reported these active limits: " + names +
                        L". Thermal slowdown means cooling is not keeping up; a hardware slowdown or power brake can "
                        L"also come from the power supply. This is a snapshot from the moment of the check.";
        p.recommendation = L"Check the card's temperature and fans, case airflow, and the power cables to the card.";
    } else if (mask & nv::kReasonSwPowerCap) {
        p.status = Status::Info;
        p.title = L"The graphics card was running at its power limit";
        p.explanation = L"Under load, modern cards boost until they reach their power limit; this is normal operation "
                        L"and not a fault.";
    } else {
        p.status = Status::Ok;
        p.title = (mask & nv::kReasonGpuIdle) ? L"The graphics card was idle and not held back"
                                              : L"The graphics card was not held back by heat or power limits";
        p.explanation = L"No thermal, power or hardware slowdown was active when the check ran.";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void ecc(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"gpu.ecc-errors");
    const auto enabled = f.flag(fact::kGpuEccEnabled);
    if (!enabled.present() || !enabled.value) return;  // No ECC on this card: nothing to judge.
    const auto lifetime = f.number(fact::kGpuEccUncorrectedAggregate);
    const auto sinceBoot = f.number(fact::kGpuEccUncorrectedVolatile);
    const auto corrected = f.number(fact::kGpuEccCorrectedAggregate);
    if (noteUnavailable(lifetime, r, c, L"graphics memory ECC errors", out)) return;
    FindingParts p;
    p.evidence = evidenceFrom({enabled.property, lifetime.property, sinceBoot.property, corrected.property});
    const double uncorrected = std::max(lifetime.present() ? lifetime.value : 0.0, sinceBoot.present() ? sinceBoot.value : 0.0);
    if (uncorrected > 0) {
        p.status = Status::Confirmed;
        p.tags = TagSet{Tag::Wear};
        p.title = num(uncorrected) + L" uncorrected graphics memory error(s)";
        p.explanation = L"The card's ECC found memory errors it could not repair. Data processed on the GPU may have "
                        L"been wrong, and the video memory may be failing.";
        p.recommendation = L"Note the counts, update the driver, and contact the vendor if they keep rising.";
    } else if (corrected.present() && corrected.value > 0) {
        p.status = Status::Info;
        p.title = num(corrected.value) + L" corrected graphics memory error(s) over the card's lifetime";
        p.explanation = L"ECC found and repaired these errors. A few over a long life are normal; a fast-growing count "
                        L"is worth watching.";
    } else {
        if (!lifetime.present()) return;
        p.status = Status::Ok;
        p.title = L"No graphics memory ECC errors";
        p.explanation = L"The card has ECC enabled and reports no memory errors.";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

void driverAge(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"gpu.driver-age");
    const auto days = f.number(fact::kGpuDriverAgeDays);
    if (noteUnavailable(days, r, c, L"the graphics driver date", out) || !days.present()) return;
    FindingParts p;
    p.evidence = evidenceFrom({days.property, f.text(L"gpu.driver_date").property, f.text(L"gpu.driver_version").property});
    const double years = static_cast<double>(static_cast<long long>(days.value / 365.25 * 10.0)) / 10.0;
    if (days.value >= threshold::kGpuDriverAgeDaysPossible) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Maintenance};
        p.title = L"The graphics driver is " + num(years) + L" years old";
        p.explanation = L"Old graphics drivers miss bug fixes, game optimisations and security fixes. An old driver is "
                        L"not a fault by itself (some computers need the maker's tested version); the 2-year limit is a "
                        L"rule of thumb.";
        p.recommendation = L"Check the graphics vendor's or the computer maker's site for a newer driver.";
    } else {
        p.status = Status::Ok;
        p.title = L"The graphics driver is recent (" + num(days.value) + L" days old)";
        p.explanation = L"Based on the driver package date.";
    }
    out.push_back(makeFinding(r, c, std::move(p)));
}

}  // namespace

void evaluateGpu(const Report& report, std::vector<Finding>& out) {
    for (const Component& c : report.components) {
        if (c.category != Category::Graphics) continue;
        const Facts f(c);
        temperature(c, f, out);
        throttling(c, f, out);
        ecc(c, f, out);
        driverAge(c, f, out);
    }
}

std::span<const RuleInfo> gpuRules() { return kRules; }

}  // namespace pchc::rules
