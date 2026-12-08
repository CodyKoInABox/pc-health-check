#include <cmath>
#include <string>

#include "core/compare/report_reader.h"
#include "core/export/report_export.h"
#include "sample_report.h"
#include "test_support.h"

using pchc::compare::readReportJson;

namespace {

bool sameValue(const pchc::Value& a, const pchc::Value& b) {
    if (a.index() != b.index()) return false;
    if (const auto* d = std::get_if<double>(&a)) {
        const double e = std::get<double>(b);
        return (std::isnan(*d) && std::isnan(e)) || *d == e;
    }
    if (const auto* u = std::get_if<pchc::Unavailable>(&a)) return u->reason == std::get<pchc::Unavailable>(b).reason;
    if (const auto* x = std::get_if<bool>(&a)) return *x == std::get<bool>(b);
    if (const auto* x = std::get_if<std::int64_t>(&a)) return *x == std::get<std::int64_t>(b);
    return std::get<std::wstring>(a) == std::get<std::wstring>(b);
}

std::string replaceFirst(std::string s, const std::string& from, const std::string& to) {
    const auto at = s.find(from);
    if (at != std::string::npos) s.replace(at, from.size(), to);
    return s;
}

std::string sampleJson() { return pchc::exporting::toJson(pchc::test::makeSampleReport()); }

}  // namespace

TEST_CASE("reader: the exporter's JSON reads back to the same report") {
    const pchc::Report in = pchc::test::makeSampleReport();
    auto out = readReportJson(pchc::exporting::toJson(in));
    CHECK(out.ok());
    if (!out) return;
    CHECK(out->toolVersion == in.toolVersion);
    CHECK(out->machineName == in.machineName);
    CHECK(out->startedUnixMs == in.startedUnixMs);
    CHECK(out->finishedUnixMs == in.finishedUnixMs);
    CHECK(out->elevated == in.elevated);
    CHECK(out->components.size() == in.components.size());
    for (std::size_t i = 0; i < in.components.size() && i < out->components.size(); ++i) {
        const auto& a = in.components[i];
        const auto& b = out->components[i];
        CHECK(a.id == b.id && a.name == b.name && a.category == b.category);
        CHECK(a.properties.size() == b.properties.size());
        for (std::size_t p = 0; p < a.properties.size() && p < b.properties.size(); ++p) {
            CHECK(a.properties[p].key == b.properties[p].key);
            CHECK(a.properties[p].unit == b.properties[p].unit);
            CHECK(a.properties[p].source == b.properties[p].source);
            CHECK(sameValue(a.properties[p].value, b.properties[p].value));
        }
    }
    CHECK(out->findings.size() == in.findings.size());
    for (std::size_t i = 0; i < in.findings.size() && i < out->findings.size(); ++i) {
        const auto& a = in.findings[i];
        const auto& b = out->findings[i];
        CHECK(a.ruleId == b.ruleId && a.category == b.category && a.status == b.status);
        CHECK(a.tags.bits() == b.tags.bits());
        CHECK(a.subject == b.subject && a.title == b.title);
        CHECK(a.explanation == b.explanation && a.recommendation == b.recommendation);
        CHECK(a.evidence.size() == b.evidence.size());
    }
    CHECK(out->runs.size() == in.runs.size());
    for (std::size_t i = 0; i < in.runs.size() && i < out->runs.size(); ++i) {
        CHECK(in.runs[i].id == out->runs[i].id && in.runs[i].outcome == out->runs[i].outcome);
        CHECK(in.runs[i].durationMs == out->runs[i].durationMs && in.runs[i].message == out->runs[i].message);
    }
}

TEST_CASE("reader: a newer schema version is refused with a clear message") {
    auto r = readReportJson(replaceFirst(sampleJson(), "\"schemaVersion\": 1", "\"schemaVersion\": 2"));
    CHECK(!r.ok());
    CHECK(r.error().find(L"newer") != std::wstring::npos);
    CHECK(r.error().find(L"Update") != std::wstring::npos);
}

TEST_CASE("reader: bad schema versions and foreign documents are refused") {
    const std::string good = sampleJson();
    CHECK(!readReportJson(replaceFirst(good, "\"schemaVersion\": 1", "\"schemaVersion\": 0")).ok());
    CHECK(!readReportJson(replaceFirst(good, "\"schemaVersion\": 1", "\"schemaVersion\": -3")).ok());
    CHECK(!readReportJson(replaceFirst(good, "\"schemaVersion\": 1", "\"schemaVersion\": \"1\"")).ok());
    CHECK(!readReportJson(replaceFirst(good, "\"schemaVersion\": 1", "\"schemaVersion\": 1.0")).ok());
    CHECK(!readReportJson(replaceFirst(good, "\"schemaVersion\": 1,", "")).ok());
    CHECK(!readReportJson(replaceFirst(good, "pc-health-check-report", "other-report")).ok());
    CHECK(!readReportJson("[]").ok());
    CHECK(!readReportJson("42").ok());
    CHECK(!readReportJson("{}").ok());
    CHECK(!readReportJson("{\"name\":\"package.json\",\"version\":\"1.0.0\"}").ok());
    auto notJson = readReportJson("<html>not a report</html>");
    CHECK(!notJson.ok());
    CHECK(notJson.error().find(L"not valid JSON") != std::wstring::npos);
}

TEST_CASE("reader: unknown fields and unknown tags are ignored") {
    std::string j = sampleJson();
    j = replaceFirst(j, "\"format\":", "\"futureField\": {\"a\": [1, 2, 3]},\n  \"format\":");
    j = replaceFirst(j, "\"tags\": [", "\"tags\": [\"from-the-future\", ");
    auto r = readReportJson(j);
    CHECK(r.ok());
    if (r) CHECK(r->findings.size() == pchc::test::makeSampleReport().findings.size());
}

TEST_CASE("reader: wrong field types name the path that is wrong") {
    const std::string good = sampleJson();
    auto badCategory = readReportJson(replaceFirst(good, "\"id\": \"storage/disk0\",\n      \"category\": \"storage\"", "\"id\": \"storage/disk0\",\n      \"category\": \"toaster\""));
    CHECK(!badCategory.ok());
    CHECK(badCategory.error().find(L"category") != std::wstring::npos);
    auto badType = readReportJson(replaceFirst(good, "\"type\": \"int\"", "\"type\": \"complex\""));
    CHECK(!badType.ok());
    CHECK(badType.error().find(L"properties") != std::wstring::npos);
    CHECK(!readReportJson(replaceFirst(good, "\"startedUnixMs\": 1000000000123", "\"startedUnixMs\": \"soon\"")).ok());
    CHECK(!readReportJson(replaceFirst(good, "\"status\": \"confirmed\"", "\"status\": \"fine\"")).ok());
    CHECK(!readReportJson(replaceFirst(good, "\"components\": [", "\"components\": {}, \"x\": [")).ok());
}

TEST_CASE("reader: every truncation of a real report is refused without crashing") {
    const std::string good = sampleJson();
    CHECK(readReportJson(good).ok());
    for (std::size_t n = 0; n < good.size(); n += 7) CHECK(!readReportJson(good.substr(0, n)).ok());
    CHECK(!readReportJson(good.substr(0, good.size() - 3)).ok());
}

TEST_CASE("reader: mutated and garbage input never crashes") {
    const std::string good = sampleJson();
    unsigned state = 987654321u;
    auto next = [&] {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    };
    for (int i = 0; i < 3000; ++i) {
        std::string s = good;
        for (int e = 0, n = 1 + static_cast<int>(next() % 5); e < n; ++e) {
            const std::size_t at = next() % s.size();
            switch (next() % 4) {
                case 0: s[at] = static_cast<char>(next() & 0xFF); break;
                case 1: s.erase(at, 1 + next() % 40); break;
                case 2: s.insert(at, 1, static_cast<char>(next() & 0xFF)); break;
                default: s[at] = "{}[]\",:0-"[next() % 9]; break;
            }
            if (s.empty()) s = "{";
        }
        (void)readReportJson(s);
    }
    for (int i = 0; i < 300; ++i) {
        std::string s(next() % 200, ' ');
        for (char& c : s) c = static_cast<char>(next() & 0xFF);
        (void)readReportJson(s);
    }
}
