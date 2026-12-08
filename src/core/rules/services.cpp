#include "core/rules/services.h"

#include "core/rules/thresholds.h"
#include "core/services/services_report.h"

namespace pchc::rules {
namespace {

constexpr Category Cfg = Category::Configuration;
constexpr Category Stab = Category::Stability;

constexpr RuleInfo kRules[] = {
    {L"services.auto-stopped", Stab, L"Automatic services stopped with an error",
     L"service.auto_failed, service.exit_code, service.start_type, service.state",
     L"Automatic service, stopped, Win32 exit code not 0 or 1077, not trigger-start and not on the by-design list = possible; "
     L"state alone is never judged",
     L"Service Control Manager (QueryServiceStatusEx, QueryServiceConfig2 trigger and delayed-start info); Microsoft, "
     L"ERROR_SERVICE_NEVER_STARTED (1077)"},
    {L"services.crash-events", Stab, L"Services that keep crashing or failing to start",
     L"service.crash_events, service.start_failures, service.event_days",
     L">= 3 events (7031, 7034, 7000, 7009, 7023) for one service in 30 days = possible; 2 = information; folded into the "
     L"missing-binary or auto-stopped finding when that one already explains the service",
     L"Heuristic; System log, provider Service Control Manager"},
    {L"services.core-disabled", Cfg, L"Core Windows services that are disabled",
     L"service.core_disabled, service.core_role, service.start_type",
     L"A service Microsoft lists as \"don't disable\" (Event Log, Cryptographic Services, Windows Time, Security Center, WMI, "
     L"DHCP Client, DNS Client, Task Scheduler, User Profile Service, Group Policy Client, Update Orchestrator, Windows "
     L"Modules Installer, Update Medic) set to Disabled = possible",
     L"Microsoft Learn, Guidance on configuring system services (Windows IoT Enterprise)"},
    {L"services.missing-binary", Cfg, L"Services whose program is missing",
     L"service.binary_missing, service.binary, service.start_type",
     L"A service outside the Windows folder, not disabled, whose executable every lookup reports as not found = possible",
     L"Service ImagePath resolved as CreateProcess does; GetFileAttributes"},
    {L"services.overall", Cfg, L"Services without problems",
     L"services.total, services.unreadable, services.events_recent",
     L"Nothing above flagged = ok; unreadable services or an unreadable System log = could not verify",
     L"EnumServicesStatusEx over the Service Control Manager"},
};

const RuleInfo& rule(std::wstring_view id) { return lookup(kRules, id); }

std::wstring countText(double n, const wchar_t* one, const wchar_t* many) { return num(n) + L" " + (n == 1 ? one : many); }

void autoStopped(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto failed = f.flag(fact::kSvcAutoFailed);
    if (!failed.present() || !failed.value) return;
    const auto code = f.number(fact::kSvcExitCode);
    const auto meaning = f.text(L"service.exit_text");
    FindingParts p;
    p.status = Status::Possible;
    p.tags = TagSet{Tag::Maintenance};
    p.evidence = evidenceFrom({failed.property, code.property, f.text(fact::kSvcStartType).property, f.text(fact::kSvcState).property});
    p.title = c.name + L" is set to start automatically but is stopped";
    if (code.present()) p.title += L" (exit code " + num(code.value) + L")";
    p.explanation = L"Windows starts automatic services at boot, and this one stopped with an error instead of running or stopping "
                    L"cleanly. Services that start only when needed (trigger-start) and a few that stop themselves when their "
                    L"work is done are not counted, so a stopped service alone would not have been flagged.";
    if (meaning.present()) p.explanation += L" Windows describes the exit code as: " + meaning.value;
    p.recommendation = L"Open services.msc, look at this service's Recovery and Log On tabs, and check the Application and System "
                       L"event logs around the time it stopped. If you no longer use the program, set the service to Manual "
                       L"or Disabled yourself.";
    out.push_back(makeFinding(rule(L"services.auto-stopped"), c, std::move(p)));
}

// When another finding already explains a service (its program is missing, or it is stopped
// with an error), its crash and start-failure events are the same story: they become evidence
// there instead of a second finding for the same service.
void foldEvents(const Facts& f, Finding& into) {
    const auto crashes = f.number(fact::kSvcCrashEvents);
    const auto starts = f.number(fact::kSvcStartFailures);
    const double nCrash = crashes.present() ? crashes.value : 0, nStart = starts.present() ? starts.value : 0;
    if (nCrash + nStart <= 0) return;
    const auto days = f.number(fact::kSvcEventDays);
    for (const Property* p : {crashes.property, starts.property, days.property})
        if (p) into.evidence.push_back(evidenceOf(*p));
    std::wstring what;
    if (nCrash > 0) what += L"crashed " + countText(nCrash, L"time", L"times");
    if (nStart > 0) what += (what.empty() ? L"" : L" and ") + std::wstring(L"failed to start ") + countText(nStart, L"time", L"times");
    into.explanation += L" The System log shows it " + what + (days.present() ? L" in the last " + num(days.value) + L" days" : L"") + L".";
}

void crashEvents(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto crashes = f.number(fact::kSvcCrashEvents);
    const auto starts = f.number(fact::kSvcStartFailures);
    if (!crashes.present() && !starts.present()) return;
    const auto days = f.number(fact::kSvcEventDays);
    const double nCrash = crashes.present() ? crashes.value : 0, nStart = starts.present() ? starts.value : 0;
    const double total = nCrash + nStart;
    if (total <= 0) return;
    FindingParts p;
    p.evidence = evidenceFrom({crashes.property, starts.property, days.property});
    std::wstring what;
    if (nCrash > 0) what += L"crashed " + countText(nCrash, L"time", L"times");
    if (nStart > 0) what += (what.empty() ? L"" : L" and ") + std::wstring(L"failed to start or stopped with an error ") +
                            countText(nStart, L"time", L"times");
    const std::wstring window = days.present() ? L" in the last " + num(days.value) + L" days" : L"";
    p.title = c.name + L" " + what + window;
    if (total >= threshold::kServiceEventsRepeated) {
        p.status = Status::Possible;
        p.tags = TagSet{Tag::Maintenance};
        p.explanation = L"The Service Control Manager logged this repeatedly. A crash means the service's process ended without "
                        L"stopping normally; Windows may have restarted it each time. A repeating pattern usually points at the "
                        L"program or its driver rather than at a one-off bad shutdown.";
        p.recommendation = L"Update or reinstall the program the service belongs to, and look up the event in the System log "
                           L"(source Service Control Manager) for the exact error. If you do not use it, disable the service yourself.";
    } else {
        p.status = Status::Info;
        p.explanation = L"Shown for information. A few events can come from a bad shutdown or a dependency that was not ready yet; "
                        L"it is only reported as a possible problem when it keeps happening.";
    }
    out.push_back(makeFinding(rule(L"services.crash-events"), c, std::move(p)));
}

void coreDisabled(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto disabled = f.flag(fact::kSvcCoreDisabled);
    if (!disabled.present() || !disabled.value) return;
    const auto role = f.text(fact::kSvcCoreRole);
    FindingParts p;
    p.status = Status::Possible;
    p.tags = TagSet{Tag::Misconfiguration};
    p.evidence = evidenceFrom({disabled.property, role.property, f.text(fact::kSvcStartType).property});
    p.title = c.name + L" is disabled";
    p.explanation = L"Microsoft lists this as a service that should not be disabled" +
                    (role.present() ? L": with it off, " + role.value + L"." : std::wstring(L".")) +
                    L" Some \"debloat\" or tweak tools disable it.";
    p.recommendation = L"Set its Startup type back to Automatic (or Manual, if that was the default) in services.msc, then start it.";
    out.push_back(makeFinding(rule(L"services.core-disabled"), c, std::move(p)));
}

void missingBinary(const Component& c, const Facts& f, std::vector<Finding>& out) {
    const auto missing = f.flag(fact::kSvcBinaryMissing);
    if (!missing.present() || !missing.value) return;
    const auto path = f.text(fact::kSvcBinary);
    const auto start = f.text(fact::kSvcStartType);
    const auto key = f.text(L"service.name");
    FindingParts p;
    p.status = Status::Possible;
    p.tags = TagSet{Tag::Maintenance, Tag::Misconfiguration};
    p.evidence = evidenceFrom({missing.property, path.property, start.property});
    p.title = c.name + L" points to a program that is not there";
    p.explanation = L"The service is registered with Windows, but its program" + (path.present() ? L" (" + path.value + L")" : std::wstring()) +
                    L" was not found. This is usually a leftover from software that was removed without cleaning up.";
    if (start.present() && start.value.starts_with(L"Automatic"))
        p.explanation += L" It is set to start automatically, so Windows logs an error at every start-up.";
    p.recommendation = L"Reinstall the program if you still use it. If it was removed on purpose, the leftover entry can be deleted from an "
                       L"administrator Command Prompt with: sc delete " + (key.present() ? key.value : std::wstring(L"<service name>")) +
                       L" (check the name first; this tool never changes services itself).";
    out.push_back(makeFinding(rule(L"services.missing-binary"), c, std::move(p)));
}

void overall(const Component& c, const Facts& f, bool anyProblem, std::vector<Finding>& out) {
    const RuleInfo& r = rule(L"services.overall");
    const auto total = f.number(fact::kSvcTotal);
    const auto unreadable = f.number(fact::kSvcUnreadable);
    const auto events = f.number(fact::kSvcEventCount);
    if (!total.present() && !total.unavailable() && !events.unavailable()) return;
    noteUnavailable(total, r, c, L"The list of Windows services", out);
    noteUnavailable(events, r, c, L"Service crash events in the System log", out);
    if (unreadable.present() && unreadable.value > 0) {
        const auto reason = f.text(L"services.unreadable_reason");
        FindingParts p;
        p.status = Status::Info;
        p.evidence = evidenceFrom({unreadable.property, reason.property});
        p.title = countText(unreadable.value, L"service's settings", L"services' settings") + L" could not be read";
        p.explanation = L"Those services were not judged. " + (reason.present() ? L"Windows said: " + reason.value + L". " : std::wstring()) +
                        L"Running as administrator can read more of them.";
        out.push_back(makeFinding(r, c, std::move(p)));
    }
    if (total.present() && events.present() && !anyProblem) {
        FindingParts p;
        p.status = Status::Ok;
        p.evidence = evidenceFrom({total.property, events.property});
        p.title = L"No service problems found (" + num(total.value) + L" services checked)";
        p.explanation = L"No automatic service is stopped with an error, no core Windows service is disabled, no third-party service "
                        L"points at a missing program, and no service crashed repeatedly in the last 30 days.";
        out.push_back(makeFinding(r, c, std::move(p)));
    }
}

}  // namespace

std::span<const RuleInfo> servicesRules() { return kRules; }

void evaluateServices(const Report& report, std::vector<Finding>& out) {
    const std::size_t before = out.size();
    const Component* summary = nullptr;
    for (const Component& c : report.components) {
        if (!std::wstring_view(c.id).starts_with(services::kServicesIdPrefix)) continue;
        if (c.id == L"services/summary") {
            summary = &c;
            continue;
        }
        const Facts f(c);
        const std::size_t first = out.size();
        missingBinary(c, f, out);
        autoStopped(c, f, out);
        if (out.size() > first) foldEvents(f, out[first]);
        else crashEvents(c, f, out);
        coreDisabled(c, f, out);
    }
    bool anyProblem = false;
    for (std::size_t i = before; i < out.size(); ++i) anyProblem = anyProblem || severityRank(out[i].status) >= 2;
    if (summary) overall(*summary, Facts(*summary), anyProblem, out);
}

}  // namespace pchc::rules
