#include "core/model.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace pchc {
namespace {

std::wstring widenAscii(const char* first, const char* last) { return std::wstring(first, last); }

std::wstring formatDouble(double d) {
    if (std::isnan(d)) return L"NaN";
    if (std::isinf(d)) return d > 0 ? L"Inf" : L"-Inf";
    // Shortest of %.15g / %.17g that round-trips. (std::to_chars would be ideal but adds
    // ~190 KB of tables to a static mingw build.) The app never calls setlocale, so the
    // C locale applies and the decimal separator is always '.'.
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.15g", d);
    if (std::strtod(buf, nullptr) != d) std::snprintf(buf, sizeof buf, "%.17g", d);
    const char* end = buf;
    while (*end) ++end;
    return widenAscii(buf, end);
}

template <class... Ts>
struct Overloaded : Ts... {
    using Ts::operator()...;
};
template <class... Ts>
Overloaded(Ts...) -> Overloaded<Ts...>;

}  // namespace

std::wstring formatValue(const Value& v) {
    return std::visit(Overloaded{
                          [](const Unavailable&) { return std::wstring(L"Unavailable"); },
                          [](bool b) { return std::wstring(b ? L"Yes" : L"No"); },
                          [](std::int64_t i) { return std::to_wstring(i); },
                          [](double d) { return formatDouble(d); },
                          [](const std::wstring& s) { return s; },
                      },
                      v);
}

std::array<CategorySummary, kCategoryCount> summarize(const std::vector<Finding>& findings) {
    std::array<CategorySummary, kCategoryCount> out{};
    for (std::size_t i = 0; i < kCategoryCount; ++i) out[i].category = static_cast<Category>(i);
    for (const Finding& f : findings) {
        CategorySummary& s = out[static_cast<std::size_t>(f.category)];
        s.worst = worse(s.worst, f.status);
        switch (f.status) {
            case Status::Ok:
            case Status::Info: ++s.ok; break;
            case Status::Unavailable: ++s.unavailable; break;
            case Status::Possible: ++s.possible; break;
            case Status::Confirmed: ++s.confirmed; break;
        }
    }
    return out;
}

std::wstring_view toString(Category c) noexcept {
    switch (c) {
        case Category::System: return L"System";
        case Category::Processor: return L"Processor";
        case Category::Memory: return L"Memory";
        case Category::Storage: return L"Storage";
        case Category::Graphics: return L"Graphics";
        case Category::Battery: return L"Battery";
        case Category::Thermal: return L"Thermal";
        case Category::Stability: return L"Stability";
        case Category::OsIntegrity: return L"OS Integrity";
        case Category::Security: return L"Security";
        case Category::Configuration: return L"Configuration";
        case Category::Performance: return L"Performance";
    }
    return L"?";
}

std::wstring_view toString(Status s) noexcept {
    switch (s) {
        case Status::Ok: return L"OK";
        case Status::Info: return L"Info";
        case Status::Unavailable: return L"Unavailable";
        case Status::Possible: return L"Possible problem";
        case Status::Confirmed: return L"Problem";
    }
    return L"?";
}

std::wstring_view toString(RunOutcome o) noexcept {
    switch (o) {
        case RunOutcome::Completed: return L"Completed";
        case RunOutcome::Partial: return L"Partial";
        case RunOutcome::Skipped: return L"Skipped";
        case RunOutcome::Failed: return L"Failed";
        case RunOutcome::Cancelled: return L"Cancelled";
    }
    return L"?";
}

std::string_view toId(Category c) noexcept {
    switch (c) {
        case Category::System: return "system";
        case Category::Processor: return "processor";
        case Category::Memory: return "memory";
        case Category::Storage: return "storage";
        case Category::Graphics: return "graphics";
        case Category::Battery: return "battery";
        case Category::Thermal: return "thermal";
        case Category::Stability: return "stability";
        case Category::OsIntegrity: return "os-integrity";
        case Category::Security: return "security";
        case Category::Configuration: return "configuration";
        case Category::Performance: return "performance";
    }
    return "unknown";
}

std::string_view toId(Status s) noexcept {
    switch (s) {
        case Status::Ok: return "ok";
        case Status::Info: return "info";
        case Status::Unavailable: return "unavailable";
        case Status::Possible: return "possible";
        case Status::Confirmed: return "confirmed";
    }
    return "unknown";
}

std::string_view toId(RunOutcome o) noexcept {
    switch (o) {
        case RunOutcome::Completed: return "completed";
        case RunOutcome::Partial: return "partial";
        case RunOutcome::Skipped: return "skipped";
        case RunOutcome::Failed: return "failed";
        case RunOutcome::Cancelled: return "cancelled";
    }
    return "unknown";
}

std::string_view toId(Tag t) noexcept {
    switch (t) {
        case Tag::Wear: return "wear";
        case Tag::Maintenance: return "maintenance";
        case Tag::Bottleneck: return "bottleneck";
        case Tag::Misconfiguration: return "misconfiguration";
        case Tag::Security: return "security";
    }
    return "unknown";
}

}  // namespace pchc
