#include "core/overview/labels.h"
#include "core/overview/system_overview.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::overview;

TEST_CASE("unknown keys are shown as they are, known keys get a label") {
    CHECK(propertyLabel(L"bios.age_years") == L"BIOS age");
    CHECK(propertyLabel(L"something.else") == L"something.else");
    CHECK(propertyLabel(L"") == L"");
}

TEST_CASE("every property the overview emits has a label") {
    for (const Component& c : buildSystemOverview(SystemRaw{}).components)
        for (const Property& p : c.properties) CHECK(propertyLabel(p.key) != p.key);
}
