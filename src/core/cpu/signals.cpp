#include "core/cpu/signals.h"

#include <cmath>

#include "core/format.h"
#include "core/text.h"

namespace pchc::cpu {
namespace {

double round1(double v) { return std::round(v * 10.0) / 10.0; }

// The first failure reason among the samples, for "all samples failed".
template <class Get>
std::wstring firstError(const std::vector<PerfSample>& samples, Get get) {
    for (const PerfSample& s : samples)
        if (!get(s)) return get(s).error();
    return L"no samples";
}

}  // namespace

PerfSummary summarizePerf(const std::vector<PerfSample>& samples) {
    PerfSummary s;
    s.samples = static_cast<unsigned>(samples.size());
    double busy = 0, mhz = 0, minLimit = 1e9;
    unsigned nBusy = 0, nMhz = 0, nLimit = 0, nLimited = 0;
    for (const PerfSample& p : samples) {
        if (p.busyPct) busy += *p.busyPct, ++nBusy;
        if (p.frequencyMHz && p.performancePct && *p.frequencyMHz > 0) mhz += *p.frequencyMHz * *p.performancePct / 100.0, ++nMhz;
        if (p.limitPct) {
            ++nLimit;
            minLimit = std::min(minLimit, *p.limitPct);
            if (*p.limitPct < kPerformanceLimitUnlimitedPct) ++nLimited;
        }
    }
    s.busyPct = nBusy ? Result<double>(round1(busy / nBusy)) : Result<double>::fail(firstError(samples, [](const PerfSample& x) -> const Result<double>& { return x.busyPct; }));
    if (nMhz) s.effectiveMHz = std::round(mhz / nMhz);
    else {
        const std::wstring a = firstError(samples, [](const PerfSample& x) -> const Result<double>& { return x.frequencyMHz; });
        const std::wstring b = firstError(samples, [](const PerfSample& x) -> const Result<double>& { return x.performancePct; });
        s.effectiveMHz = Result<double>::fail(a == L"no samples" ? b : a);
    }
    if (nLimit) {
        s.limitMinPct = round1(minLimit);
        s.limited = nLimited * 2 >= nLimit;
    } else {
        const std::wstring why = firstError(samples, [](const PerfSample& x) -> const Result<double>& { return x.limitPct; });
        s.limitMinPct = Result<double>::fail(why);
        s.limited = Result<bool>::fail(why);
    }
    return s;
}

Result<std::wstring> microcodeRevision(std::span<const std::uint8_t> bytes, std::wstring_view vendor) {
    if (bytes.size() != 8) return Result<std::wstring>::fail(L"the registry value has " + std::to_wstring(bytes.size()) + L" bytes, expected 8");
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(bytes[i]) << (8 * i);
    std::uint32_t rev;
    if (vendor == L"GenuineIntel") rev = static_cast<std::uint32_t>(v >> 32);
    else if (vendor == L"AuthenticAMD") rev = static_cast<std::uint32_t>(v);
    else return Result<std::wstring>::fail(L"the revision encoding of vendor \"" + std::wstring(vendor) + L"\" is not known");
    if (rev == 0) return Result<std::wstring>::fail(L"the registry records revision 0 (no update information)");
    return hex(rev);  // Already "0x..." upper case.
}

Result<double> acpiZoneCelsius(std::int64_t tenthsKelvin) {
    const double c = round1(static_cast<double>(tenthsKelvin) / 10.0 - 273.15);
    if (c < 10.0 || c > 105.0)
        return Result<double>::fail(L"the zone reports " + formatDecimal(c, 1) + L" \u00b0C, which is not plausible; the firmware probably reports a fixed or uninitialised value");
    return c;
}

}  // namespace pchc::cpu
