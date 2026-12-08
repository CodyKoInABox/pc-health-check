#include "core/rules/facts.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::rules;

namespace {

Component sample() {
    Component c;
    c.id = L"storage/disk0";
    c.category = Category::Storage;
    c.name = L"Disk 0";
    c.properties = {
        {L"i", Value{std::int64_t{7}}, L"h", L"NVMe SMART log"},
        {L"d", Value{2.5}, L"", L"src"},
        {L"b", Value{true}, L"", L"src"},
        {L"s", Value{std::wstring{L"SSD"}}, L"", L"src"},
        {L"u", Value{Unavailable{L"needs administrator rights"}}, L"", L"src"},
    };
    return c;
}

}  // namespace

TEST_CASE("facts: numbers accept integers and doubles") {
    const Component c = sample();
    const Facts f(c);
    CHECK(f.number(L"i").present());
    CHECK(f.number(L"i").value == 7.0);
    CHECK(f.number(L"d").value == 2.5);
}

TEST_CASE("facts: wrong type counts as not provided, never as a guess") {
    const Component c = sample();
    const Facts f(c);
    CHECK(f.number(L"s").state == FactState::Missing);
    CHECK(f.flag(L"i").state == FactState::Missing);
    CHECK(f.text(L"b").state == FactState::Missing);
}

TEST_CASE("facts: unavailable keeps the collector's reason") {
    const Component c = sample();
    const Facts f(c);
    const auto n = f.number(L"u");
    CHECK(n.unavailable());
    CHECK(n.reason == L"needs administrator rights");
    CHECK(f.flag(L"u").unavailable());
}

TEST_CASE("facts: absent keys are Missing") {
    const Component c = sample();
    CHECK(Facts(c).number(L"nope").state == FactState::Missing);
}

TEST_CASE("evidenceOf names the source and shows the unit") {
    const Component c = sample();
    const Evidence e = evidenceOf(c.properties[0]);
    CHECK(e.source == L"NVMe SMART log");
    CHECK(e.detail == L"i = 7 h");
    CHECK(evidenceOf(c.properties[4]).detail == L"u = Unavailable");
}
