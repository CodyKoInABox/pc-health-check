#include <algorithm>
#include <fstream>
#include <sstream>

#include "core/compare/report_reader.h"
#include "core/guide/plain_text.h"
#include "core/rules/rules.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::guide;

namespace {

Report loadFixture(const char* name) {
    std::ifstream in(std::string(PCHC_SOURCE_DIR) + "/tests/fixtures/" + name, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    auto r = compare::readReportJson(ss.str());
    CHECK(r.ok());
    return r ? *r : Report{};
}

// The user's second real report (Windows 10 22H2, i9-9900K, standard user), sanitized.
[[maybe_unused]] Report secondReport() { return loadFixture("real-pc-2026-12-08-second.json"); }

[[maybe_unused]] Finding finding(const wchar_t* rule, Status s, const wchar_t* subject, Category c = Category::System) {
    Finding f;
    f.ruleId = rule;
    f.status = s;
    f.subject = subject;
    f.title = std::wstring(subject) + L" title";
    f.category = c;
    return f;
}

}  // namespace

TEST_CASE("guide: every rule in the catalogue has everyday wording") {
    for (const rules::RuleInfo& r : rules::ruleCatalog()) {
        const auto t = plainTextFor(r.id);
        CHECK(t.has_value());
        if (t) CHECK(!t->headline.empty() && !t->why.empty());
    }
    CHECK(!plainTextFor(L"no.such-rule"));
}

TEST_CASE("guide: status words and the legend") {
    CHECK(statusWord(Status::Confirmed) == L"Problem");
    CHECK(statusWord(Status::Unavailable) == L"Couldn't check");
    CHECK(statusMeaning(Status::Possible).starts_with(L"Possible problem: "));
}
