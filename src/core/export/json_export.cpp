// JSON exporter. The layout is documented in docs/REPORT-FORMAT.md; changing a field's
// name, type or meaning requires bumping Report::kSchemaVersion.
#include <cmath>
#include <string_view>
#include <variant>

#include "core/active/active_report.h"
#include "core/export/encoding.h"
#include "core/export/report_export.h"
#include "core/export/timefmt.h"

namespace pchc::exporting {
namespace {

// Minimal pretty-printing JSON writer. Misuse (e.g. a value without a key inside an
// object) is a programming error caught by the unit tests, not at run time.
class JsonWriter {
public:
    explicit JsonWriter(std::string& out) : out_(out) {}

    void beginObject() { open('{'); }
    void endObject() { close('}'); }
    void beginArray() { open('['); }
    void endArray() { close(']'); }

    void key(std::string_view name) {
        separator();
        appendJsonString(out_, name);
        out_ += ": ";
        afterKey_ = true;
    }

    void value(std::wstring_view s) { scalar([&] { appendJsonString(out_, s); }); }
    void value(std::string_view s) { scalar([&] { appendJsonString(out_, s); }); }
    void value(const char* s) { value(std::string_view(s)); }
    void value(bool b) { scalar([&] { out_ += b ? "true" : "false"; }); }
    void value(std::int64_t n) { scalar([&] { out_ += std::to_string(n); }); }
    void value(std::uint32_t n) { scalar([&] { out_ += std::to_string(n); }); }
    void value(std::size_t n) { scalar([&] { out_ += std::to_string(n); }); }
    void rawNumber(const std::wstring& ascii) {
        scalar([&] {
            for (wchar_t c : ascii) out_.push_back(static_cast<char>(c));
        });
    }
    void null() { scalar([&] { out_ += "null"; }); }

    template <class V>
    void field(std::string_view name, const V& v) {
        key(name);
        value(v);
    }

private:
    template <class Fn>
    void scalar(Fn&& write) {
        separator();
        write();
    }

    void open(char c) {
        separator();
        out_.push_back(c);
        ++depth_;
        first_ = true;
    }
    void close(char c) {
        --depth_;
        if (!first_) newline();
        out_.push_back(c);
        first_ = false;
    }
    // Emits the comma/newline/indent that precedes the next element.
    void separator() {
        if (afterKey_) {
            afterKey_ = false;
            return;
        }
        if (depth_ == 0) return;
        if (!first_) out_.push_back(',');
        newline();
        first_ = false;
    }
    void newline() {
        out_.push_back('\n');
        out_.append(static_cast<std::size_t>(depth_) * 2, ' ');
    }

    std::string& out_;
    int depth_ = 0;
    bool first_ = true;
    bool afterKey_ = false;
};

void writeProperty(JsonWriter& w, const Property& p) {
    w.beginObject();
    w.field("key", p.key);
    if (const auto* u = std::get_if<Unavailable>(&p.value)) {
        w.field("type", "unavailable");
        w.field("reason", u->reason);
    } else if (const auto* b = std::get_if<bool>(&p.value)) {
        w.field("type", "bool");
        w.field("value", *b);
    } else if (const auto* i = std::get_if<std::int64_t>(&p.value)) {
        w.field("type", "int");
        w.field("value", *i);
    } else if (const auto* d = std::get_if<double>(&p.value)) {
        w.field("type", "float");
        w.key("value");
        if (std::isfinite(*d)) {
            w.rawNumber(formatValue(p.value));
        } else {
            // JSON has no NaN/Infinity: the number is null and `special` says which one.
            w.null();
            w.field("special", std::isnan(*d) ? "nan" : (*d > 0 ? "inf" : "-inf"));
        }
    } else {
        w.field("type", "string");
        w.field("value", std::get<std::wstring>(p.value));
    }
    w.field("unit", p.unit);
    w.field("source", p.source);
    w.endObject();
}

void writeFinding(JsonWriter& w, const Finding& f) {
    w.beginObject();
    w.field("ruleId", f.ruleId);
    w.field("category", toId(f.category));
    w.field("status", toId(f.status));
    if (active::isActiveTestFinding(f)) w.field("activeTest", true);  // Optional; see REPORT-FORMAT.md.
    w.key("tags");
    w.beginArray();
    for (Tag t : kAllTags)
        if (f.tags.has(t)) w.value(toId(t));
    w.endArray();
    w.field("subject", f.subject);
    w.field("title", f.title);
    w.field("explanation", f.explanation);
    w.field("recommendation", f.recommendation);
    w.key("evidence");
    w.beginArray();
    for (const Evidence& e : f.evidence) {
        w.beginObject();
        w.field("source", e.source);
        w.field("detail", e.detail);
        w.endObject();
    }
    w.endArray();
    w.endObject();
}

}  // namespace

std::string toJson(const Report& report) {
    std::string out;
    out.reserve(4096 + report.components.size() * 512 + report.findings.size() * 768);
    JsonWriter w(out);

    w.beginObject();
    w.field("schemaVersion", static_cast<std::int64_t>(Report::kSchemaVersion));
    w.field("format", "pc-health-check-report");

    w.key("tool");
    w.beginObject();
    w.field("name", "PC Health Check");
    w.field("version", report.toolVersion);
    w.endObject();

    w.key("machine");
    w.beginObject();
    w.field("name", report.machineName);
    w.endObject();

    w.key("run");
    w.beginObject();
    w.field("startedUtc", formatIsoUtc(report.startedUnixMs));
    w.field("finishedUtc", formatIsoUtc(report.finishedUnixMs));
    w.field("startedUnixMs", report.startedUnixMs);
    w.field("finishedUnixMs", report.finishedUnixMs);
    w.field("elevated", report.elevated);
    w.endObject();

    const auto summary = summarize(report.findings);
    std::size_t confirmed = 0, possible = 0, unavailable = 0, ok = 0;
    for (const CategorySummary& s : summary) {
        confirmed += s.confirmed;
        possible += s.possible;
        unavailable += s.unavailable;
        ok += s.ok;
    }
    w.key("summary");
    w.beginObject();
    w.key("totals");
    w.beginObject();
    w.field("confirmed", confirmed);
    w.field("possible", possible);
    w.field("unavailable", unavailable);
    w.field("ok", ok);
    w.endObject();
    w.key("categories");
    w.beginArray();
    for (const CategorySummary& s : summary) {
        w.beginObject();
        w.field("category", toId(s.category));
        w.field("checked", s.checked());
        w.key("worst");  // Null when nothing was checked: "ok" would claim a health we never verified.
        if (s.checked()) w.value(toId(s.worst));
        else w.null();
        w.field("confirmed", s.confirmed);
        w.field("possible", s.possible);
        w.field("unavailable", s.unavailable);
        w.field("ok", s.ok);
        w.endObject();
    }
    w.endArray();
    w.endObject();

    w.key("components");
    w.beginArray();
    for (const Component& c : report.components) {
        w.beginObject();
        w.field("id", c.id);
        w.field("category", toId(c.category));
        w.field("name", c.name);
        if (active::isActiveTestComponent(c)) w.field("activeTest", true);  // Optional; see REPORT-FORMAT.md.
        w.key("properties");
        w.beginArray();
        for (const Property& p : c.properties) writeProperty(w, p);
        w.endArray();
        w.endObject();
    }
    w.endArray();

    w.key("findings");
    w.beginArray();
    for (const Finding& f : report.findings) writeFinding(w, f);
    w.endArray();

    w.key("collectors");
    w.beginArray();
    for (const CollectorRun& r : report.runs) {
        w.beginObject();
        w.field("id", r.id);
        if (active::isActiveTestRun(r)) w.field("activeTest", true);  // Optional; see REPORT-FORMAT.md.
        w.field("name", r.name);
        w.field("outcome", toId(r.outcome));
        w.field("durationMs", r.durationMs);
        w.field("message", r.message);
        w.endObject();
    }
    w.endArray();

    w.endObject();
    out.push_back('\n');
    return out;
}

}  // namespace pchc::exporting
