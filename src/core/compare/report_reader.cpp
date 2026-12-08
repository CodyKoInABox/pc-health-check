#include "core/compare/report_reader.h"

#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <string>

#include "core/compare/json_value.h"
#include "core/text.h"

namespace pchc::compare {
namespace {

constexpr std::string_view kFormatMarker = "pc-health-check-report";

constexpr std::array<Category, kCategoryCount> kCategories = {
    Category::System,   Category::Processor,   Category::Memory,   Category::Storage,
    Category::Graphics, Category::Battery,     Category::Thermal,  Category::Stability,
    Category::OsIntegrity, Category::Security, Category::Configuration, Category::Performance};
constexpr std::array<Status, 5> kStatuses = {Status::Ok, Status::Info, Status::Unavailable, Status::Possible,
                                             Status::Confirmed};
constexpr std::array<RunOutcome, 5> kOutcomes = {RunOutcome::Completed, RunOutcome::Partial, RunOutcome::Skipped,
                                                 RunOutcome::Failed, RunOutcome::Cancelled};

template <class E, std::size_t N>
std::optional<E> fromId(const std::array<E, N>& all, std::string_view id) {
    for (E e : all)
        if (toId(e) == id) return e;
    return std::nullopt;
}

// Accumulates the first error with the JSON path it was found at ("components[2].category").
class Reader {
public:
    Result<Report> read(const JsonValue& root) {
        if (!root.isObject()) return fail(L"the file is JSON, but not a PC Health Check report (the top level is not an object)");
        const JsonValue* format = root.find("format");
        if (!format || !format->isString() || format->text != kFormatMarker)
            return fail(L"the file is JSON, but not a PC Health Check report (the \"format\" marker is missing or different)");
        const JsonValue* version = root.find("schemaVersion");
        if (!version || !version->isInt()) return fail(L"the report has no valid \"schemaVersion\"");
        if (version->integer > Report::kSchemaVersion)
            return fail(L"this report uses format version " + std::to_wstring(version->integer) +
                        L", which is newer than this program understands (version " +
                        std::to_wstring(Report::kSchemaVersion) + L"). Update PC Health Check to open it");
        if (version->integer < 1) return fail(L"the report has an invalid \"schemaVersion\" (" + std::to_wstring(version->integer) + L")");

        Report r;
        if (const JsonValue* tool = root.find("tool"); tool && tool->isObject()) {
            if (const JsonValue* v = tool->find("version"); v && v->isString()) r.toolVersion = utf8ToWide(v->text);
        }
        if (const JsonValue* machine = root.find("machine"); machine && machine->isObject()) {
            if (const JsonValue* n = machine->find("name"); n && n->isString()) r.machineName = utf8ToWide(n->text);
        }
        const JsonValue* run = root.find("run");
        if (!run || !run->isObject()) return fail(L"missing \"run\" section");
        if (!integer(*run, "startedUnixMs", L"run", r.startedUnixMs)) return failure();
        if (!integer(*run, "finishedUnixMs", L"run", r.finishedUnixMs)) return failure();
        if (const JsonValue* e = run->find("elevated"); e && e->isBool()) r.elevated = e->boolean;

        const JsonValue* components = root.find("components");
        if (!components || !components->isArray()) return fail(L"missing \"components\" list");
        for (std::size_t i = 0; i < components->items.size(); ++i) {
            Component c;
            if (!component(components->items[i], L"components[" + std::to_wstring(i) + L"]", c)) return failure();
            r.components.push_back(std::move(c));
        }
        const JsonValue* findings = root.find("findings");
        if (!findings || !findings->isArray()) return fail(L"missing \"findings\" list");
        for (std::size_t i = 0; i < findings->items.size(); ++i) {
            Finding f;
            if (!finding(findings->items[i], L"findings[" + std::to_wstring(i) + L"]", f)) return failure();
            r.findings.push_back(std::move(f));
        }
        if (const JsonValue* collectors = root.find("collectors"); collectors && collectors->isArray()) {
            for (std::size_t i = 0; i < collectors->items.size(); ++i) {
                CollectorRun c;
                if (!collector(collectors->items[i], L"collectors[" + std::to_wstring(i) + L"]", c)) return failure();
                r.runs.push_back(std::move(c));
            }
        }
        return r;
    }

private:
    std::wstring error_;

    Result<Report> fail(std::wstring message) {
        error_ = std::move(message);
        return failure();
    }
    Result<Report> failure() const { return Result<Report>::fail(error_); }
    bool bad(const std::wstring& path, const std::wstring& what) {
        error_ = path + L": " + what;
        return false;
    }

    bool integer(const JsonValue& obj, const char* key, const std::wstring& path, std::int64_t& out) {
        const JsonValue* v = obj.find(key);
        const std::wstring where = path + L"." + utf8ToWide(key);
        if (!v) return bad(where, L"missing");
        if (!v->isInt()) return bad(where, L"expected a whole number");
        out = v->integer;
        return true;
    }

    bool requiredString(const JsonValue& obj, const char* key, const std::wstring& path, std::wstring& out) {
        const JsonValue* v = obj.find(key);
        const std::wstring where = path + L"." + utf8ToWide(key);
        if (!v) return bad(where, L"missing");
        if (!v->isString()) return bad(where, L"expected text");
        out = utf8ToWide(v->text);
        return true;
    }

    bool optionalString(const JsonValue& obj, const char* key, const std::wstring& path, std::wstring& out) {
        const JsonValue* v = obj.find(key);
        if (!v) return true;
        if (!v->isString()) return bad(path + L"." + utf8ToWide(key), L"expected text");
        out = utf8ToWide(v->text);
        return true;
    }

    bool property(const JsonValue& j, const std::wstring& path, Property& p) {
        if (!j.isObject()) return bad(path, L"expected an object");
        if (!requiredString(j, "key", path, p.key)) return false;
        if (!optionalString(j, "unit", path, p.unit)) return false;
        if (!optionalString(j, "source", path, p.source)) return false;
        const JsonValue* type = j.find("type");
        if (!type || !type->isString()) return bad(path + L".type", L"missing or not text");
        const JsonValue* value = j.find("value");
        if (type->text == "unavailable") {
            std::wstring reason;
            if (!optionalString(j, "reason", path, reason)) return false;
            p.value = Unavailable{std::move(reason)};
        } else if (type->text == "bool") {
            if (!value || !value->isBool()) return bad(path + L".value", L"expected true or false");
            p.value = value->boolean;
        } else if (type->text == "int") {
            if (!value || !value->isInt()) return bad(path + L".value", L"expected a whole number");
            p.value = value->integer;
        } else if (type->text == "float") {
            if (value && value->isNumber()) {
                p.value = value->asDouble();
            } else if (value && value->isNull()) {
                const JsonValue* special = j.find("special");
                if (!special || !special->isString()) return bad(path + L".special", L"expected \"nan\", \"inf\" or \"-inf\"");
                if (special->text == "nan") p.value = std::numeric_limits<double>::quiet_NaN();
                else if (special->text == "inf") p.value = std::numeric_limits<double>::infinity();
                else if (special->text == "-inf") p.value = -std::numeric_limits<double>::infinity();
                else return bad(path + L".special", L"unknown value");
            } else {
                return bad(path + L".value", L"expected a number");
            }
        } else if (type->text == "string") {
            if (!value || !value->isString()) return bad(path + L".value", L"expected text");
            p.value = utf8ToWide(value->text);
        } else {
            return bad(path + L".type", L"unknown value type \"" + utf8ToWide(type->text) + L"\"");
        }
        return true;
    }

    bool category(const JsonValue& obj, const std::wstring& path, Category& out) {
        const JsonValue* v = obj.find("category");
        if (!v || !v->isString()) return bad(path + L".category", L"missing or not text");
        const auto c = fromId(kCategories, v->text);
        if (!c) return bad(path + L".category", L"unknown category \"" + utf8ToWide(v->text) + L"\"");
        out = *c;
        return true;
    }

    bool component(const JsonValue& j, const std::wstring& path, Component& c) {
        if (!j.isObject()) return bad(path, L"expected an object");
        if (!requiredString(j, "id", path, c.id)) return false;
        if (!category(j, path, c.category)) return false;
        if (!optionalString(j, "name", path, c.name)) return false;
        const JsonValue* props = j.find("properties");
        if (!props || !props->isArray()) return bad(path + L".properties", L"missing or not a list");
        for (std::size_t i = 0; i < props->items.size(); ++i) {
            Property p;
            if (!property(props->items[i], path + L".properties[" + std::to_wstring(i) + L"]", p)) return false;
            c.properties.push_back(std::move(p));
        }
        return true;
    }

    bool finding(const JsonValue& j, const std::wstring& path, Finding& f) {
        if (!j.isObject()) return bad(path, L"expected an object");
        if (!requiredString(j, "ruleId", path, f.ruleId)) return false;
        if (!category(j, path, f.category)) return false;
        const JsonValue* status = j.find("status");
        if (!status || !status->isString()) return bad(path + L".status", L"missing or not text");
        const auto s = fromId(kStatuses, status->text);
        if (!s) return bad(path + L".status", L"unknown status \"" + utf8ToWide(status->text) + L"\"");
        f.status = *s;
        if (const JsonValue* tags = j.find("tags"); tags && tags->isArray()) {
            for (const JsonValue& t : tags->items) {
                if (!t.isString()) continue;
                for (Tag tag : kAllTags)
                    if (toId(tag) == t.text) f.tags.add(tag);  // Tags from a future version are ignored.
            }
        }
        if (!optionalString(j, "subject", path, f.subject)) return false;
        if (!optionalString(j, "title", path, f.title)) return false;
        if (!optionalString(j, "explanation", path, f.explanation)) return false;
        if (!optionalString(j, "recommendation", path, f.recommendation)) return false;
        if (const JsonValue* ev = j.find("evidence"); ev && ev->isArray()) {
            for (std::size_t i = 0; i < ev->items.size(); ++i) {
                const JsonValue& e = ev->items[i];
                const std::wstring ePath = path + L".evidence[" + std::to_wstring(i) + L"]";
                if (!e.isObject()) return bad(ePath, L"expected an object");
                Evidence item;
                if (!optionalString(e, "source", ePath, item.source)) return false;
                if (!optionalString(e, "detail", ePath, item.detail)) return false;
                f.evidence.push_back(std::move(item));
            }
        }
        return true;
    }

    bool collector(const JsonValue& j, const std::wstring& path, CollectorRun& c) {
        if (!j.isObject()) return bad(path, L"expected an object");
        if (!requiredString(j, "id", path, c.id)) return false;
        if (!optionalString(j, "name", path, c.name)) return false;
        if (!optionalString(j, "message", path, c.message)) return false;
        const JsonValue* outcome = j.find("outcome");
        if (!outcome || !outcome->isString()) return bad(path + L".outcome", L"missing or not text");
        const auto o = fromId(kOutcomes, outcome->text);
        if (!o) return bad(path + L".outcome", L"unknown outcome \"" + utf8ToWide(outcome->text) + L"\"");
        c.outcome = *o;
        if (const JsonValue* d = j.find("durationMs"); d && d->isInt() && d->integer >= 0 &&
                                                       d->integer <= std::numeric_limits<std::uint32_t>::max())
            c.durationMs = static_cast<std::uint32_t>(d->integer);
        return true;
    }
};

}  // namespace

Result<Report> readReportJson(std::string_view json) {
    auto parsed = parseJson(json);
    if (!parsed) return Result<Report>::fail(L"the file is not valid JSON: " + parsed.error());
    return Reader().read(*parsed);
}

}  // namespace pchc::compare
