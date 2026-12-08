#include "core/services/services_report.h"

#include <algorithm>
#include <map>

#include "core/format.h"
#include "core/rules/facts.h"
#include "core/rules/thresholds.h"
#include "core/text.h"

namespace pchc::services {
namespace {

namespace fact = rules::fact;

constexpr const wchar_t* kSrcEnum = L"Service Control Manager (EnumServicesStatusEx)";
constexpr const wchar_t* kSrcConfig = L"Service Control Manager (QueryServiceConfig)";
constexpr const wchar_t* kSrcEvents = L"System event log (Service Control Manager)";
constexpr const wchar_t* kSrcFile = L"File system (GetFileAttributes)";

std::wstring lower(std::wstring_view s) {
    std::wstring out(s);
    for (wchar_t& c : out)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return out;
}

struct Builder {
    Component c;
    Builder(std::wstring id, std::wstring name) : c{std::move(id), Category::Configuration, std::move(name), {}} {}
    void add(const wchar_t* key, Value v, const wchar_t* source, const wchar_t* unit = L"") {
        c.properties.push_back({key, std::move(v), unit, source});
    }
    void count(const wchar_t* key, std::size_t n, const wchar_t* source) { add(key, Value{static_cast<std::int64_t>(n)}, source); }
};

struct Pending {
    const ServiceSnapshot* snapshot = nullptr;
    const ServiceEventGroup* events = nullptr;
    std::wstring name;
    bool flagged = false;
};

void addService(Builder& b, const ServiceSnapshot& s) {
    b.add(L"service.name", Value{s.name}, kSrcEnum);
    b.add(fact::kSvcState, Value{std::wstring(runStateName(s.state))}, kSrcEnum);
    if (!s.config) {
        b.add(fact::kSvcStartType, Value{Unavailable{s.config.error()}}, kSrcConfig);
        return;
    }
    b.add(fact::kSvcStartType, Value{startTypeLabel(*s.config)}, kSrcConfig);
    if (s.state == RunState::Stopped && s.win32ExitCode != 0 && s.win32ExitCode != kExitNeverStarted) {
        b.add(fact::kSvcExitCode, Value{std::int64_t{s.win32ExitCode}}, kSrcEnum);
        if (!s.exitText.empty()) b.add(L"service.exit_text", Value{s.exitText}, kSrcEnum);
        if (s.specificExitCode != 0) b.add(L"service.specific_exit_code", Value{std::int64_t{s.specificExitCode}}, kSrcEnum);
    }
}

}  // namespace

std::wstring serviceComponentId(std::wstring_view key) {
    std::uint64_t h = 0xcbf29ce484222325ull;  // FNV-1a 64 offset basis
    for (unsigned char ch : wideToUtf8(lower(key))) {
        h ^= ch;
        h *= 0x100000001b3ull;  // FNV prime
    }
    static constexpr wchar_t kDigits[] = L"0123456789abcdef";
    std::wstring id(kServicesIdPrefix);
    for (int shift = 60; shift >= 0; shift -= 4) id.push_back(kDigits[(h >> shift) & 0xF]);
    return id;
}

std::vector<Component> buildServicesComponents(const ServicesInputs& in) {
    std::vector<Component> out;

    // --- Roll-up -------------------------------------------------------------------------
    Builder sum(L"services/summary", L"Services");
    std::size_t total = 0, automatic = 0, running = 0, unreadable = 0;
    std::wstring unreadableReason;
    if (in.scan) {
        for (const ServiceSnapshot& s : *in.scan) {
            if (s.perUserInstance) continue;
            ++total;
            if (s.state == RunState::Running) ++running;
            if (!s.config) {
                ++unreadable;
                if (unreadableReason.empty()) unreadableReason = s.config.error();
            } else if (s.config->start == StartType::Automatic) {
                ++automatic;
            }
        }
        sum.count(fact::kSvcTotal, total, kSrcEnum);
        sum.count(fact::kSvcAutomatic, automatic, kSrcConfig);
        sum.count(L"services.running", running, kSrcEnum);
        sum.count(fact::kSvcUnreadable, unreadable, kSrcConfig);
        if (unreadable != 0) sum.add(L"services.unreadable_reason", Value{unreadableReason}, kSrcConfig);
    } else {
        sum.add(fact::kSvcTotal, Value{Unavailable{in.scan.error()}}, kSrcEnum);
    }
    if (in.events) {
        std::size_t events = 0;
        for (const ServiceEventGroup& g : *in.events) events += static_cast<std::size_t>(g.total());
        sum.count(fact::kSvcEventCount, events, kSrcEvents);
        sum.count(L"services.event_services", in.events->size(), kSrcEvents);
        sum.add(fact::kSvcEventDays, Value{std::int64_t{in.eventDays}}, kSrcEvents, L"days");
        if (in.eventsCapped) sum.add(L"services.events_capped", Value{true}, kSrcEvents);
    } else {
        sum.add(fact::kSvcEventCount, Value{Unavailable{in.events.error()}}, kSrcEvents);
    }
    out.push_back(std::move(sum.c));

    // --- Services that need a look --------------------------------------------------------
    std::map<std::wstring, Pending> pending;  // id -> pending; ordered by id for stable output.
    std::map<std::wstring, std::wstring> byName;  // lower-case display or key name -> component id
    if (in.scan) {
        for (const ServiceSnapshot& s : *in.scan) {
            if (s.perUserInstance) continue;
            const std::wstring id = serviceComponentId(s.name);
            Pending& p = pending[id];
            p.snapshot = &s;
            p.name = s.displayName.empty() ? s.name : s.displayName;
            byName[lower(s.name)] = id;
            if (!s.displayName.empty()) byName.emplace(lower(s.displayName), id);
        }
    }
    if (in.events) {
        for (const ServiceEventGroup& g : *in.events) {
            if (g.total() < rules::threshold::kServiceEventsListed) continue;
            const auto known = byName.find(lower(g.name));
            const std::wstring id = known != byName.end() ? known->second : serviceComponentId(g.name);
            Pending& p = pending[id];
            if (known == byName.end()) p.name = g.name;
            p.events = &g;
            p.flagged = true;
        }
    }

    for (auto& [id, p] : pending) {
        bool failed = false, coreDisabled = false, binaryMissing = false;
        const CoreService* core = nullptr;
        if (const ServiceSnapshot* s = p.snapshot; s && s->config) {
            failed = checkAutomatic(*s).verdict == AutoStartVerdict::Failed;
            core = findCoreService(s->name);
            coreDisabled = core && s->config->start == StartType::Disabled;
            binaryMissing = s->config->binary && s->config->binary->state == BinaryState::Missing && s->config->binary->thirdParty &&
                            s->config->start != StartType::Disabled;
        }
        if (!p.flagged && !failed && !coreDisabled && !binaryMissing) continue;

        Builder b(id, p.name);
        if (p.snapshot) addService(b, *p.snapshot);
        if (failed) b.add(fact::kSvcAutoFailed, Value{true}, kSrcEnum);
        if (coreDisabled) {
            b.add(fact::kSvcCoreDisabled, Value{true}, kSrcConfig);
            b.add(fact::kSvcCoreRole, Value{std::wstring(core->role)}, L"Microsoft, Guidance on configuring system services");
        }
        if (const ServiceSnapshot* s = p.snapshot; s && s->config && s->config->binary) {
            const BinaryCheck& bin = *s->config->binary;
            if (!bin.path.empty()) b.add(fact::kSvcBinary, Value{bin.path}, kSrcConfig);
            if (binaryMissing) b.add(fact::kSvcBinaryMissing, Value{true}, kSrcFile);
            b.add(L"service.third_party", Value{bin.thirdParty}, kSrcConfig);
        }
        if (p.events) {
            b.add(fact::kSvcCrashEvents, Value{std::int64_t{p.events->crashes}}, kSrcEvents);
            b.add(fact::kSvcStartFailures, Value{std::int64_t{p.events->startFailures}}, kSrcEvents);
            b.add(fact::kSvcEventDays, Value{std::int64_t{in.eventDays}}, kSrcEvents, L"days");
            if (p.events->firstSeen) b.add(L"service.first_event", Value{formatUtc(*p.events->firstSeen)}, kSrcEvents);
            if (p.events->lastSeen) b.add(L"service.last_event", Value{formatUtc(*p.events->lastSeen)}, kSrcEvents);
        }
        out.push_back(std::move(b.c));
    }
    return out;
}

std::wstring propertyLabel(const std::wstring& key) {
    static const std::map<std::wstring, std::wstring> kLabels = {
        {L"services.total", L"Services checked"},
        {L"services.automatic", L"Automatic services"},
        {L"services.running", L"Running services"},
        {L"services.unreadable", L"Services whose settings could not be read"},
        {L"services.unreadable_reason", L"Why (first one)"},
        {L"services.events_recent", L"Failure events in the System log"},
        {L"services.event_services", L"Services with failure events"},
        {L"services.events_capped", L"Event list was cut short"},
        {L"service.name", L"Service name"},
        {L"service.start_type", L"Start type"},
        {L"service.state", L"State"},
        {L"service.auto_failed", L"Automatic but stopped with an error"},
        {L"service.exit_code", L"Exit code"},
        {L"service.exit_text", L"Exit code meaning"},
        {L"service.specific_exit_code", L"Service-specific exit code"},
        {L"service.core_disabled", L"Core Windows service is disabled"},
        {L"service.core_role", L"Without it"},
        {L"service.binary", L"Executable"},
        {L"service.binary_missing", L"Executable not found"},
        {L"service.third_party", L"Outside the Windows folder"},
        {L"service.crash_events", L"Crashes (7031, 7034)"},
        {L"service.start_failures", L"Start failures and errors (7000, 7009, 7023)"},
        {L"service.event_days", L"Event window"},
        {L"service.first_event", L"First event"},
        {L"service.last_event", L"Latest event"},
    };
    const auto it = kLabels.find(key);
    return it != kLabels.end() ? it->second : key;
}

}  // namespace pchc::services
