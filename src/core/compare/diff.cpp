#include "core/compare/diff.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

#include "core/format.h"

namespace pchc::compare {
namespace {

constexpr double kMsPerDay = 86'400'000.0;
constexpr double kDaysPerMonth = 30.4375;
constexpr wchar_t kNotInOlder[] = L"not in older report";
constexpr wchar_t kNotInNewer[] = L"not in newer report";

// ---- number and value formatting ------------------------------------------------------------

std::wstring num(double v) {
    if (std::isnan(v)) return L"NaN";
    if (std::isinf(v)) return v > 0 ? L"+inf" : L"-inf";
    const double r = std::round(v * 100.0) / 100.0;
    if (r == std::round(r) && std::fabs(r) < 1e15) return std::to_wstring(static_cast<long long>(r));
    std::wstring s = formatDecimal(r, 2);
    while (!s.empty() && s.back() == L'0') s.pop_back();
    if (!s.empty() && s.back() == L'.') s.pop_back();
    return s;
}

std::wstring withUnit(std::wstring text, const std::wstring& unit) {
    if (!unit.empty()) text += L" " + unit;
    return text;
}

std::wstring signedNum(double v, const std::wstring& unit) {
    std::wstring s = num(v);
    if (v > 0) s = L"+" + s;
    return withUnit(std::move(s), unit);
}

std::wstring valueText(const Property& p) {
    if (const auto* u = std::get_if<Unavailable>(&p.value))
        return u->reason.empty() ? L"unavailable" : L"unavailable (" + u->reason + L")";
    if (const auto* i = std::get_if<std::int64_t>(&p.value)) return withUnit(std::to_wstring(*i), p.unit);
    if (const auto* d = std::get_if<double>(&p.value)) return withUnit(num(*d), p.unit);
    return withUnit(formatValue(p.value), p.unit);
}

std::optional<double> numberOf(const Value& v) {
    if (const auto* i = std::get_if<std::int64_t>(&v)) return static_cast<double>(*i);
    if (const auto* d = std::get_if<double>(&v); d && std::isfinite(*d)) return *d;
    return std::nullopt;
}

std::optional<double> numberOfProperty(const Property* p) {
    if (!p) return std::nullopt;
    return numberOf(p->value);
}

bool sameValue(const Value& a, const Value& b) {
    if (a.index() != b.index()) return false;
    if (const auto* x = std::get_if<bool>(&a)) return *x == std::get<bool>(b);
    if (const auto* x = std::get_if<std::int64_t>(&a)) return *x == std::get<std::int64_t>(b);
    if (const auto* x = std::get_if<double>(&a)) {
        const double y = std::get<double>(b);
        return (std::isnan(*x) && std::isnan(y)) || *x == y;
    }
    return std::get<std::wstring>(a) == std::get<std::wstring>(b);
}

const Property* findProperty(const Component& c, std::wstring_view key) {
    for (const Property& p : c.properties)
        if (p.key == key) return &p;
    return nullptr;
}

// ---- time ---------------------------------------------------------------------------------

struct Interval {
    bool known = false;
    double days = 0;
    double hours = 0;
};

// ---- component identity ---------------------------------------------------------------------

bool startsWith(const std::wstring& s, std::wstring_view prefix) { return s.compare(0, prefix.size(), prefix) == 0; }

// Components that describe one run's incidents, not the machine: their ids are numbered per run.
bool isRunSpecific(const Component& c) { return startsWith(c.id, L"events/incident/") || startsWith(c.id, L"dumps/file/"); }

// Class of hardware a component stands for, or nullptr for components that are not parts.
const wchar_t* hardwareClass(const Component& c) {
    if (startsWith(c.id, L"storage/disk")) return L"Disk";
    if (startsWith(c.id, L"gpu/")) return L"Graphics adapter";
    if (startsWith(c.id, L"memory/module/")) return L"Memory module";
    if (startsWith(c.id, L"storage/volume/")) return L"Volume";
    if (startsWith(c.id, L"devices/") && c.id != L"devices/summary") return L"Device";
    if (startsWith(c.id, L"battery/") && c.id != L"battery/none") return L"Battery";
    return nullptr;
}

std::wstring textProperty(const Component& c, std::wstring_view key) {
    if (const Property* p = findProperty(c, key))
        if (const auto* s = std::get_if<std::wstring>(&p->value)) return *s;
    return {};
}

// Ids that carry an enumeration index (gpu/0, memory/module/1) change when hardware is added
// or removed, so those parts are matched by what they are instead of where they were listed.
std::wstring baseIdentity(const Component& c) {
    if (startsWith(c.id, L"gpu/")) {
        const std::wstring name = textProperty(c, L"gpu.name");
        return L"gpu:" + (name.empty() ? c.name : name);
    }
    if (startsWith(c.id, L"memory/module/")) {
        const std::wstring slot = textProperty(c, L"memory.module_slot");
        return slot.empty() ? c.id : L"dimm:" + slot;
    }
    return c.id;
}

struct Entry {
    const Component* component;
    std::wstring identity;
    bool paired = false;
};

std::vector<Entry> indexComponents(const Report& r) {
    std::vector<Entry> out;
    std::map<std::wstring, int> seen;
    for (const Component& c : r.components) {
        if (isRunSpecific(c)) continue;
        std::wstring id = baseIdentity(c);
        if (const int n = ++seen[id]; n > 1) id += L"#" + std::to_wstring(n);
        out.push_back({&c, std::move(id), false});
    }
    return out;
}

// Elevated and non-elevated runs identify a drive differently (no serial number without admin
// rights), so unmatched disks with the same model and size are paired as a last resort.
std::wstring diskFallbackKey(const Component& c) {
    if (!startsWith(c.id, L"storage/disk")) return {};
    const std::wstring model = textProperty(c, L"disk.model");
    const auto size = numberOfProperty(findProperty(c, L"disk.capacity_gb"));
    if (model.empty() || !size) return {};
    return model + L"|" + num(*size);
}

// ---- building changes -----------------------------------------------------------------------

class Differ {
public:
    Differ(const Report& older, const Report& newer, Interval interval) : o_(older), n_(newer), iv_(interval) {}

    std::vector<Change> run(std::vector<std::wstring>& warnings) {
        diffComponents(warnings);
        diffFindings();
        std::stable_sort(out_.begin(), out_.end(), [](const Change& a, const Change& b) {
            if (a.group != b.group) return a.group < b.group;
            if (a.notable != b.notable) return a.notable;
            if (a.direction != b.direction) return a.direction < b.direction;  // Worse first.
            if (a.category != b.category) return a.category < b.category;
            if (a.subject != b.subject) return a.subject < b.subject;
            return a.item < b.item;
        });
        return std::move(out_);
    }

private:
    const Report& o_;
    const Report& n_;
    Interval iv_;
    std::vector<Change> out_;

    // ---- components ----
    void diffComponents(std::vector<std::wstring>& warnings) {
        std::vector<Entry> a = indexComponents(o_), b = indexComponents(n_);
        std::map<std::wstring, std::size_t> byId;
        for (std::size_t i = 0; i < b.size(); ++i) byId.emplace(b[i].identity, i);
        std::vector<std::pair<std::size_t, std::size_t>> pairs;
        for (std::size_t i = 0; i < a.size(); ++i) {
            const auto it = byId.find(a[i].identity);
            if (it == byId.end() || b[it->second].paired) continue;
            a[i].paired = b[it->second].paired = true;
            pairs.emplace_back(i, it->second);
        }
        // Last resort for disks, only when the match is unique on both sides.
        std::map<std::wstring, std::vector<std::size_t>> oldDisks, newDisks;
        for (std::size_t i = 0; i < a.size(); ++i)
            if (!a[i].paired)
                if (auto k = diskFallbackKey(*a[i].component); !k.empty()) oldDisks[k].push_back(i);
        for (std::size_t i = 0; i < b.size(); ++i)
            if (!b[i].paired)
                if (auto k = diskFallbackKey(*b[i].component); !k.empty()) newDisks[k].push_back(i);
        for (const auto& [key, olds] : oldDisks) {
            const auto it = newDisks.find(key);
            if (it == newDisks.end() || olds.size() != 1 || it->second.size() != 1) continue;
            a[olds[0]].paired = b[it->second[0]].paired = true;
            pairs.emplace_back(olds[0], it->second[0]);
        }

        for (const auto& [i, j] : pairs) diffProperties(*a[i].component, *b[j].component);

        std::size_t onlyOld = 0, onlyNew = 0;
        for (const Entry& e : a)
            if (!e.paired) {
                if (const wchar_t* cls = hardwareClass(*e.component)) addHardware(*e.component, cls, false);
                else ++onlyOld;
            }
        for (const Entry& e : b)
            if (!e.paired) {
                if (const wchar_t* cls = hardwareClass(*e.component)) addHardware(*e.component, cls, true);
                else ++onlyNew;
            }
        if (onlyOld) warnings.push_back(std::to_wstring(onlyOld) + L" item(s) of the older report have no counterpart in the newer one (another program version, or data that was not collected).");
        if (onlyNew) warnings.push_back(std::to_wstring(onlyNew) + L" item(s) of the newer report have no counterpart in the older one (another program version, or data that was not collected).");
    }

    void addHardware(const Component& c, const wchar_t* cls, bool added) {
        Change ch;
        ch.group = Group::Hardware;
        ch.kind = added ? ChangeKind::HardwareAdded : ChangeKind::HardwareRemoved;
        ch.notable = true;
        ch.category = c.category;
        ch.subject = c.name;
        ch.item = cls;
        ch.before = added ? kNotInOlder : L"present";
        ch.after = added ? L"present" : kNotInNewer;
        ch.key = c.id;
        out_.push_back(std::move(ch));
    }

    void diffProperties(const Component& oc, const Component& nc) {
        std::vector<std::wstring> keys;
        std::set<std::wstring> seen;
        for (const Component* c : {&oc, &nc})
            for (const Property& p : c->properties)
                if (seen.insert(p.key).second) keys.push_back(p.key);

        bool windowsDiffer = false;
        std::wstring windowText;
        {
            const auto a = numberOfProperty(findProperty(oc, L"events.window_days"));
            const auto b = numberOfProperty(findProperty(nc, L"events.window_days"));
            if (a && b && *a != *b) {
                windowsDiffer = true;
                windowText = num(*a) + L" days vs " + num(*b) + L" days";
            }
        }

        for (const std::wstring& key : keys) {
            const Property* po = findProperty(oc, key);
            const Property* pn = findProperty(nc, key);
            const MetricPolicy* pol = findPolicy(key);
            if (pol && pol->hidden) continue;
            Change ch;
            ch.category = nc.category;
            ch.subject = nc.name;
            ch.item = labelFor(key);
            ch.key = key;

            const bool oa = po && isAvailable(po->value), na = pn && isAvailable(pn->value);
            if (!po || !pn) {
                const Property* has = po ? po : pn;
                if (!isAvailable(has->value)) continue;  // Nothing known on either side.
                ch.group = Group::Coverage;
                ch.kind = ChangeKind::OnlyInOneReport;
                ch.before = po ? valueText(*po) : kNotInOlder;
                ch.after = pn ? valueText(*pn) : kNotInNewer;
                out_.push_back(std::move(ch));
                continue;
            }
            if (!oa && !na) continue;
            if (oa != na) {
                ch.group = Group::Coverage;
                ch.kind = ChangeKind::AvailabilityChanged;
                ch.before = valueText(*po);
                ch.after = valueText(*pn);
                out_.push_back(std::move(ch));
                continue;
            }
            if (sameValue(po->value, pn->value)) continue;

            const auto ov = numberOf(po->value), nv = numberOf(pn->value);
            const bool numeric = ov && nv;
            if (numeric && std::fabs(*nv - *ov) <= 1e-9 * std::max(1.0, std::fabs(*ov))) continue;
            ch.group = pol ? pol->group : defaultGroup(numeric);
            ch.kind = ChangeKind::ValueChanged;
            ch.before = valueText(*po);
            ch.after = valueText(*pn);
            if (numeric) numericChange(ch, pol, *ov, *nv, pn->unit.empty() ? po->unit : pn->unit, windowsDiffer, windowText);
            else ch.notable = ch.group == Group::Hardware || ch.group == Group::Software || ch.group == Group::Settings;
            out_.push_back(std::move(ch));
        }
    }

    void numericChange(Change& ch, const MetricPolicy* pol, double ov, double nv, const std::wstring& unit,
                       bool windowsDiffer, const std::wstring& windowText) {
        const double d = nv - ov;
        ch.numericDelta = d;
        ch.delta = signedNum(d, unit);
        const Trend trend = pol ? pol->trend : Trend::Neutral;
        const bool big = std::fabs(d) >= (pol ? pol->notableDelta : 0.0);
        ch.notable = big && (trend != Trend::Neutral || ch.group == Group::Hardware || ch.group == Group::Software ||
                             ch.group == Group::Settings);
        if (trend != Trend::Neutral && big) ch.direction = (d > 0) == (trend == Trend::HigherIsWorse) ? Direction::Worse : Direction::Better;
        std::vector<std::wstring> notes;

        if (pol && pol->group == Group::Temperature)
            notes.push_back(L"Temperatures follow load and room temperature; a single reading each is only a rough comparison.");
        if (pol && pol->windowed) {
            if (windowsDiffer) {
                ch.direction = Direction::Neutral;
                ch.notable = false;
                notes.push_back(L"The counting windows differ (" + windowText + L"), so these counts are not comparable.");
            } else if (d < 0) {
                notes.push_back(L"Events leave the counting window as they age, so a lower count is not proof of a fix.");
            }
        }
        if (pol && pol->monotonic && d < 0) {
            ch.direction = Direction::Neutral;
            ch.notable = true;
            notes.push_back(L"This counter normally only grows. It went down: a different drive or battery, or a reset.");
        }
        if (pol && pol->hours && d > 0 && iv_.known && d > iv_.hours * 1.1 + 2) {
            ch.direction = Direction::Neutral;
            ch.notable = true;
            notes.push_back(L"More hours than passed between the reports (" + num(std::round(iv_.hours)) +
                            L" h). Not the same drive, or the counter is unreliable.");
        }
        if (ch.group == Group::Live) {
            ch.direction = Direction::Neutral;
            ch.notable = false;
        }
        rateNotes(ch, pol, nv, d, unit, notes);
        for (const std::wstring& n : notes) ch.note += (ch.note.empty() ? L"" : L" ") + n;
    }

    void rateNotes(Change& ch, const MetricPolicy* pol, double nv, double d, const std::wstring& unit,
                   std::vector<std::wstring>& notes) {
        if (!pol || pol->rateAfterDays <= 0 || d == 0 || (pol->monotonic && d < 0)) return;
        if (!iv_.known) {
            notes.push_back(L"The time between the reports is unknown, so no rate is given.");
            return;
        }
        if (iv_.days < pol->rateAfterDays) {
            notes.push_back(L"Only " + num(std::round(iv_.days * 10) / 10) + L" days apart: too short for a meaningful rate (needs " +
                            std::to_wstring(pol->rateAfterDays) + L" or more).");
            return;
        }
        const double perMonth = d / iv_.days * kDaysPerMonth;
        ch.ratePerMonth = perMonth;
        notes.push_back(L"About " + signedNum(perMonth, unit) + L" per month over " + num(std::round(iv_.days)) +
                        L" days (average between the two readings; not a forecast).");
        if (pol->lifetime == Lifetime::None || iv_.days < 30 || std::fabs(d) < 2) return;
        double left = 0, rate = 0;
        if (pol->lifetime == Lifetime::UsedPercent && d > 0 && nv < 100) {
            rate = perMonth;
            left = 100 - nv;
        } else if (pol->lifetime == Lifetime::RemainingPercent && d < 0 && nv > 0) {
            rate = -perMonth;
            left = nv;
        } else {
            return;
        }
        const double months = left / rate;
        ch.estimatedMonthsLeft = months;
        const std::wstring when = months > 600 ? L"more than 50 years" : L"about " + num(std::round(months / 12 * 10) / 10) + L" years";
        notes.push_back(L"Estimate, not a measurement: at the pace seen here (" + signedNum(d, unit) + L" in " +
                        num(std::round(iv_.days)) + L" days) the remaining " + num(left) + L" % would last " + when +
                        L". The percentage is a whole number and wear is rarely steady, so this is only a rough guide.");
    }

    // ---- findings ----
    static bool isProblem(Status s) { return s == Status::Possible || s == Status::Confirmed; }

    static std::wstring pairKey(const Finding& f, int occurrence) {
        return f.ruleId + L"\x1f" + f.subject + L"\x1f" + std::to_wstring(occurrence);
    }

    void addFinding(ChangeKind kind, Group group, Direction dir, bool notable, const Finding& f, std::wstring before,
                    std::wstring after, std::wstring note = {}) {
        Change ch;
        ch.group = group;
        ch.kind = kind;
        ch.direction = dir;
        ch.notable = notable;
        ch.category = f.category;
        ch.subject = f.subject;
        ch.item = f.title;
        ch.before = std::move(before);
        ch.after = std::move(after);
        ch.note = std::move(note);
        ch.key = f.ruleId;
        out_.push_back(std::move(ch));
    }

    void diffFindings() {
        const auto& a = o_.findings;
        const auto& b = n_.findings;
        std::vector<int> partner(a.size(), -1);
        std::vector<bool> newTaken(b.size(), false);
        {
            std::map<std::wstring, std::size_t> byKey;
            std::map<std::wstring, int> occ;
            for (std::size_t j = 0; j < b.size(); ++j) byKey.emplace(pairKey(b[j], ++occ[b[j].ruleId + L"\x1f" + b[j].subject]), j);
            occ.clear();
            for (std::size_t i = 0; i < a.size(); ++i) {
                const auto it = byKey.find(pairKey(a[i], ++occ[a[i].ruleId + L"\x1f" + a[i].subject]));
                if (it == byKey.end() || newTaken[it->second]) continue;
                partner[i] = static_cast<int>(it->second);
                newTaken[it->second] = true;
            }
        }
        // The subject text can change while the finding stays the same (a renumbered disk).
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (partner[i] >= 0) continue;
            std::size_t oldSame = 0, newSame = 0;
            int match = -1;
            for (std::size_t k = 0; k < a.size(); ++k)
                if (partner[k] < 0 && a[k].ruleId == a[i].ruleId && a[k].category == a[i].category) ++oldSame;
            for (std::size_t j = 0; j < b.size(); ++j)
                if (!newTaken[j] && b[j].ruleId == a[i].ruleId && b[j].category == a[i].category) {
                    ++newSame;
                    match = static_cast<int>(j);
                }
            if (oldSame == 1 && newSame == 1) {
                partner[i] = match;
                newTaken[static_cast<std::size_t>(match)] = true;
            }
        }

        std::set<Category> newerChecked;
        for (const Finding& f : b) newerChecked.insert(f.category);

        for (std::size_t i = 0; i < a.size(); ++i) {
            const Finding& of = a[i];
            if (partner[i] < 0) {
                if (isProblem(of.status) && newerChecked.count(of.category))
                    addFinding(ChangeKind::FindingGone, Group::Resolved, Direction::Better, true, of, std::wstring(toString(of.status)),
                               kNotInNewer, L"No longer reported: fixed, or the item is no longer present or checked.");
                else if (isProblem(of.status))
                    addFinding(ChangeKind::FindingOther, Group::OtherFindings, Direction::Neutral, false, of,
                               std::wstring(toString(of.status)), kNotInNewer, L"The newer report has no checks in this category, so this is not a fix.");
                else
                    addFinding(ChangeKind::FindingOther, Group::OtherFindings, Direction::Neutral, false, of,
                               std::wstring(toString(of.status)), kNotInNewer);
                continue;
            }
            const Finding& nf = b[static_cast<std::size_t>(partner[i])];
            if (of.status == nf.status) continue;
            const std::wstring from(toString(of.status)), to(toString(nf.status));
            const int ro = severityRank(of.status), rn = severityRank(nf.status);
            if (isProblem(nf.status) && rn > ro) {
                addFinding(ChangeKind::FindingWorse, Group::NewProblems, Direction::Worse, true, nf, from, to,
                           of.status == Status::Unavailable ? L"This could not be verified in the older report." : L"");
            } else if (isProblem(of.status) && rn < ro && nf.status != Status::Unavailable) {
                addFinding(ChangeKind::FindingBetter, Group::Resolved, Direction::Better, true, nf, from, to);
            } else {
                addFinding(ChangeKind::FindingOther, Group::OtherFindings, Direction::Neutral, false, nf, from, to,
                           nf.status == Status::Unavailable ? L"No longer verifiable in the newer report." : L"");
            }
        }
        for (std::size_t j = 0; j < b.size(); ++j) {
            if (newTaken[j]) continue;
            const Finding& nf = b[j];
            if (isProblem(nf.status))
                addFinding(ChangeKind::FindingNew, Group::NewProblems, Direction::Worse, true, nf, kNotInOlder, std::wstring(toString(nf.status)));
            else
                addFinding(ChangeKind::FindingOther, Group::OtherFindings, Direction::Neutral, false, nf, kNotInOlder,
                           std::wstring(toString(nf.status)));
        }
    }
};

ReportInfo infoOf(const Report& r) {
    ReportInfo i;
    i.machine = r.machineName;
    i.toolVersion = r.toolVersion;
    i.startedUnixMs = r.startedUnixMs;
    i.finishedUnixMs = r.finishedUnixMs;
    i.elevated = r.elevated;
    i.components = r.components.size();
    i.findings = r.findings.size();
    return i;
}

std::wstring lower(std::wstring s) {
    for (wchar_t& c : s)
        if (c >= L'A' && c <= L'Z') c = static_cast<wchar_t>(c - L'A' + L'a');
    return s;
}

std::wstring plural(int n, const wchar_t* one, const wchar_t* many) { return std::to_wstring(n) + L" " + (n == 1 ? one : many); }

}  // namespace

Comparison compareReports(const Report& a, const Report& b) {
    Comparison c;
    const bool timesKnown = a.startedUnixMs > 0 && b.startedUnixMs > 0;
    const bool swap = timesKnown && a.startedUnixMs > b.startedUnixMs;
    const Report& older = swap ? b : a;
    const Report& newer = swap ? a : b;
    c.swapped = swap;
    c.older = infoOf(older);
    c.newer = infoOf(newer);
    Interval iv;
    if (timesKnown && newer.startedUnixMs > older.startedUnixMs) {
        const std::int64_t ms = newer.startedUnixMs - older.startedUnixMs;
        c.intervalMs = ms;
        iv = {true, static_cast<double>(ms) / kMsPerDay, static_cast<double>(ms) / 3'600'000.0};
    }

    if (swap) c.warnings.push_back(L"The reports were given newest first; they were put in time order.");
    if (!timesKnown) c.warnings.push_back(L"A report has no usable start time, so the order is as given and no rates are calculated.");
    else if (!c.intervalMs) c.warnings.push_back(L"Both reports have the same start time, so no rates are calculated.");
    if (!older.machineName.empty() && !newer.machineName.empty() && lower(older.machineName) != lower(newer.machineName))
        c.warnings.push_back(L"The reports come from different computers (" + older.machineName + L" and " + newer.machineName +
                             L"); differences may be hardware, not change over time.");
    if (older.elevated != newer.elevated)
        c.warnings.push_back(L"One report was taken with administrator rights and the other without; values that need them can be unavailable in one only.");
    if (older.toolVersion != newer.toolVersion)
        c.warnings.push_back(L"The reports come from different program versions (" + older.toolVersion + L" and " + newer.toolVersion +
                             L"); checks may have been added or changed.");
    for (std::size_t i = 0; i < kCategoryCount; ++i) {
        const auto cat = static_cast<Category>(i);
        auto has = [&](const Report& r) {
            return std::any_of(r.findings.begin(), r.findings.end(), [&](const Finding& f) { return f.category == cat; }) ||
                   std::any_of(r.components.begin(), r.components.end(), [&](const Component& k) { return k.category == cat; });
        };
        const bool ho = has(older), hn = has(newer);
        if (ho != hn)
            c.warnings.push_back(std::wstring(L"The ") + (ho ? L"newer" : L"older") + L" report has no " + std::wstring(toString(cat)) +
                                 L" data, so those items cannot be compared.");
    }

    c.changes = Differ(older, newer, iv).run(c.warnings);

    Summary& s = c.summary;
    for (const Change& ch : c.changes) {
        switch (ch.kind) {
            case ChangeKind::FindingNew: ++s.newProblems; break;
            case ChangeKind::FindingWorse: ++s.worsened; break;
            case ChangeKind::FindingGone: ++s.resolved; break;
            case ChangeKind::FindingBetter: ++s.improved; break;
            case ChangeKind::HardwareAdded: ++s.hardwareAdded; break;
            case ChangeKind::HardwareRemoved: ++s.hardwareRemoved; break;
            case ChangeKind::ValueChanged:
                if (!ch.notable) break;
                if (ch.group == Group::Hardware) ++s.hardwareChanged;
                else if (ch.direction == Direction::Worse) ++s.worseMetrics;
                else if (ch.direction == Direction::Better) ++s.betterMetrics;
                else ++s.otherNotable;
                break;
            default: break;
        }
    }
    return c;
}

Comparison compareReports(const Report& a, std::wstring labelA, const Report& b, std::wstring labelB) {
    Comparison c = compareReports(a, b);
    (c.swapped ? c.newer : c.older).source = std::move(labelA);
    (c.swapped ? c.older : c.newer).source = std::move(labelB);
    return c;
}

std::wstring headline(const Comparison& c) {
    const Summary& s = c.summary;
    std::vector<std::wstring> parts;
    if (s.newProblems) parts.push_back(plural(s.newProblems, L"new problem", L"new problems"));
    if (s.worsened) parts.push_back(plural(s.worsened, L"problem got worse", L"problems got worse"));
    if (s.resolved) parts.push_back(plural(s.resolved, L"problem resolved", L"problems resolved"));
    if (s.improved) parts.push_back(plural(s.improved, L"problem improved", L"problems improved"));
    const int hw = s.hardwareAdded + s.hardwareRemoved + s.hardwareChanged;
    if (hw) parts.push_back(plural(hw, L"hardware change", L"hardware changes"));
    if (s.worseMetrics) parts.push_back(plural(s.worseMetrics, L"value got worse", L"values got worse"));
    if (s.betterMetrics) parts.push_back(plural(s.betterMetrics, L"value improved", L"values improved"));
    if (s.otherNotable) parts.push_back(plural(s.otherNotable, L"other notable change", L"other notable changes"));
    if (parts.empty()) return L"No notable differences were found between the two reports.";
    std::wstring out;
    for (std::size_t i = 0; i < parts.size(); ++i) out += (i ? L", " : L"") + parts[i];
    return out + L".";
}

std::wstring describeInterval(const Comparison& c) {
    if (!c.intervalMs) return L"unknown";
    const std::int64_t secs = *c.intervalMs / 1000;
    return formatDuration(secs);
}

std::wstring verdict(const Change& c) {
    switch (c.kind) {
        case ChangeKind::FindingNew: return L"New problem";
        case ChangeKind::FindingGone: return L"Resolved";
        case ChangeKind::FindingWorse: return L"Worse";
        case ChangeKind::FindingBetter: return L"Better";
        case ChangeKind::FindingOther: return L"Changed";
        case ChangeKind::HardwareAdded: return L"Added";
        case ChangeKind::HardwareRemoved: return L"Removed";
        case ChangeKind::OnlyInOneReport: return c.before == kNotInOlder ? L"Not in older report" : L"Not in newer report";
        case ChangeKind::AvailabilityChanged: return L"Availability";
        case ChangeKind::ValueChanged:
            if (c.direction == Direction::Worse) return L"Worse";
            if (c.direction == Direction::Better) return L"Better";
            return L"Changed";
    }
    return L"";
}

}  // namespace pchc::compare
