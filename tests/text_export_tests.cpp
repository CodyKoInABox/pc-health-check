#include <string>

#include "core/export/encoding.h"
#include "core/export/report_export.h"
#include "core/summary.h"
#include "sample_report.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::exporting;

namespace {
bool contains(const std::string& hay, std::string_view needle) { return hay.find(needle) != std::string::npos; }
std::size_t indexOf(const std::string& hay, std::string_view needle) { return hay.find(needle); }
}  // namespace

TEST_CASE("text: empty report states that nothing was verified or run") {
    const std::string t = toText(Report{});
    CHECK(contains(t, "RESULT: No results were recorded, so nothing has been verified."));
    CHECK(contains(t, "No checks were run."));
    CHECK(contains(t, "No components were inspected."));
    CHECK(contains(t, "not checked"));
    CHECK(contains(t, "Computer : (unknown)"));
}

TEST_CASE("text: sample report separates confirmed, possible and unavailable") {
    const std::string t = toText(test::makeSampleReport());
    const auto confirmed = indexOf(t, "Confirmed problems (1)");
    const auto possible = indexOf(t, "Possible problems (1)");
    const auto unavailable = indexOf(t, "Could not verify (1)");
    const auto ok = indexOf(t, "OK and informational (1)");
    CHECK(confirmed != std::string::npos && confirmed < possible && possible < unavailable && unavailable < ok);
    // The Health summary and the tips above quote findings too; look inside each section.
    CHECK(t.find("Reallocated sectors: 24", confirmed) < possible);
    CHECK(t.find("CPU temperature could not be read", unavailable) < ok);
    CHECK(contains(t, "RESULT: 1 confirmed problem found. 1 possible problem also needs a look."));
}

TEST_CASE("text: unavailable values show their reason and available ones their unit") {
    const std::string t = toText(test::makeSampleReport());
    CHECK(contains(t, "Wear level: Unavailable (Needs administrator rights.)  [NVMe SMART/Health log (LID 02h)]"));
    CHECK(contains(t, "Die temperature: Unavailable (no reason recorded)"));
    CHECK(contains(t, "Power-on hours: 12345 h"));
    CHECK(contains(t, "Temperature: 36.5 \xC2\xB0" "C"));
}

TEST_CASE("text: multi-line values are indented and checks are listed") {
    const std::string t = toText(test::makeSampleReport());
    CHECK(contains(t, "      Meaning: The drive has remapped bad sectors.\n               This is a sign of wear.\n"));
    CHECK(contains(t, "GPU sensors: Skipped (0 ms) - Needs administrator rights."));
    CHECK(contains(t, "Hardware errors: Failed (7 ms) - Access is denied. (0x5)"));
    CHECK(contains(t, "Run as   : Administrator\n"));
    CHECK(contains(t, "Started  : 2001-09-09 01:46:40 UTC"));
}

TEST_CASE("text: output is deterministic and has no carriage returns") {
    const std::string t = toText(test::makeSampleReport());
    CHECK(t == toText(test::makeSampleReport()));
    CHECK(!contains(t, "\r"));
}

TEST_CASE("text: category lines use the same wording as the Summary tab") {
    const Report r = test::makeSampleReport();
    const std::string t = toText(r);
    bool any = false;
    for (const CategorySummary& s : summarize(r.findings)) {
        if (!s.checked()) continue;
        any = true;
        CHECK(contains(t, toUtf8(categoryHeadline(s))));
    }
    CHECK(any);
}
