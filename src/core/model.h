// Normalized diagnostic data model.
//
// Collectors record *facts* (components and their properties, each tagged with the
// interface it came from). Analysis turns facts into *findings*, each carrying the
// evidence it was based on. Nothing in this model may hold a value that was not
// measured: a missing measurement is an explicit `Unavailable` with a reason.
//
// This header is portable C++ (no Windows headers) so the model, the analysis rules
// and the exporters can be unit-tested on any host.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace pchc {

enum class Category : std::uint8_t {
    System,
    Processor,
    Memory,
    Storage,
    Graphics,
    Battery,
    Thermal,
    Stability,
    OsIntegrity,
    Security,
    Configuration,
    Performance,
};
inline constexpr std::size_t kCategoryCount = 12;

// What a finding claims. Order is not severity; use `severityRank`.
enum class Status : std::uint8_t {
    Ok,           // Checked and the evidence says healthy.
    Info,         // Neutral fact worth surfacing, no judgement.
    Unavailable,  // Could not be verified (no access, unsupported hardware, API failure).
    Possible,     // Evidence suggests a problem but is not conclusive.
    Confirmed,    // Evidence directly shows a problem.
};

// Ok/Info = 0, Unavailable = 1, Possible = 2, Confirmed = 3.
constexpr int severityRank(Status s) noexcept {
    switch (s) {
        case Status::Ok:
        case Status::Info: return 0;
        case Status::Unavailable: return 1;
        case Status::Possible: return 2;
        case Status::Confirmed: return 3;
    }
    return 0;
}
constexpr Status worse(Status a, Status b) noexcept { return severityRank(b) > severityRank(a) ? b : a; }

// Orthogonal qualifiers so the overview can answer "what shows wear" or
// "what needs maintenance" without a separate status per question.
enum class Tag : std::uint8_t {
    Wear = 1u << 0,
    Maintenance = 1u << 1,
    Bottleneck = 1u << 2,
    Misconfiguration = 1u << 3,
    Security = 1u << 4,
};

inline constexpr std::array<Tag, 5> kAllTags = {Tag::Wear, Tag::Maintenance, Tag::Bottleneck, Tag::Misconfiguration,
                                                Tag::Security};

class TagSet {
public:
    constexpr TagSet() = default;
    constexpr TagSet(std::initializer_list<Tag> tags) {
        for (Tag t : tags) add(t);
    }
    constexpr TagSet& add(Tag t) {
        bits_ = static_cast<std::uint8_t>(bits_ | static_cast<std::uint8_t>(t));
        return *this;
    }
    constexpr bool has(Tag t) const { return (bits_ & static_cast<std::uint8_t>(t)) != 0; }
    constexpr bool empty() const { return bits_ == 0; }
    constexpr std::uint8_t bits() const { return bits_; }

private:
    std::uint8_t bits_ = 0;
};

// A measurement that could not be taken, and why (shown to the user verbatim).
struct Unavailable {
    std::wstring reason;
};

using Value = std::variant<Unavailable, bool, std::int64_t, double, std::wstring>;

inline bool isAvailable(const Value& v) { return !std::holds_alternative<Unavailable>(v); }

// Locale-independent rendering for UI and text reports.
std::wstring formatValue(const Value& v);

struct Property {
    std::wstring key;
    Value value;
    std::wstring unit;    // e.g. L"°C", L"h", L"MB/s"; empty when unitless.
    std::wstring source;  // Interface the value came from, e.g. L"NVMe SMART log (0x02)".
};

// A physical or logical thing that was inspected (a disk, a GPU, the OS install...).
struct Component {
    std::wstring id;  // Stable within a machine, e.g. L"storage/disk0".
    Category category = Category::System;
    std::wstring name;
    std::vector<Property> properties;
};

struct Evidence {
    std::wstring source;  // Where it was read from.
    std::wstring detail;  // The raw observation, e.g. L"Reallocated_Sector_Ct raw=24".
};

struct Finding {
    std::wstring ruleId;  // Stable id, e.g. L"storage.smart.reallocated-sectors".
    Category category = Category::System;
    Status status = Status::Info;
    TagSet tags;
    std::wstring subject;         // What it is about, e.g. L"Disk 0: Samsung SSD 980".
    std::wstring title;           // One line.
    std::wstring explanation;     // Plain language: what it means.
    std::wstring recommendation;  // What the user can do (never done automatically).
    std::vector<Evidence> evidence;
};

enum class RunOutcome : std::uint8_t { Completed, Partial, Skipped, Failed, Cancelled };

// Per-collector bookkeeping, so the report says exactly what ran and what did not.
struct CollectorRun {
    std::wstring id;
    std::wstring name;
    RunOutcome outcome = RunOutcome::Completed;
    std::uint32_t durationMs = 0;
    std::wstring message;
};

struct Report {
    static constexpr int kSchemaVersion = 1;

    std::wstring toolVersion;
    std::wstring machineName;  // Computer name the report was taken on; empty if unknown.
    std::int64_t startedUnixMs = 0;
    std::int64_t finishedUnixMs = 0;
    bool elevated = false;
    std::vector<Component> components;
    std::vector<Finding> findings;
    std::vector<CollectorRun> runs;
};

struct CategorySummary {
    Category category = Category::System;
    Status worst = Status::Ok;
    std::size_t ok = 0;           // Ok + Info findings.
    std::size_t unavailable = 0;
    std::size_t possible = 0;
    std::size_t confirmed = 0;

    std::size_t total() const { return ok + unavailable + possible + confirmed; }
    bool checked() const { return total() != 0; }
};

std::array<CategorySummary, kCategoryCount> summarize(const std::vector<Finding>& findings);

std::wstring_view toString(Category c) noexcept;
std::wstring_view toString(Status s) noexcept;
std::wstring_view toString(RunOutcome o) noexcept;

// Stable machine-readable identifiers (lower-case ASCII). Used by the JSON export and
// by report comparison, so they must never change once released. Display names
// (`toString`) may be reworded freely.
std::string_view toId(Category c) noexcept;
std::string_view toId(Status s) noexcept;
std::string_view toId(RunOutcome o) noexcept;
std::string_view toId(Tag t) noexcept;

}  // namespace pchc
