#include "core/devices/problem_codes.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::devices;

TEST_CASE("problem codes: 0 is no problem") {
    const ProblemInfo p = describeProblem(0);
    CHECK(p.kind == ProblemKind::None && p.status == Status::Ok && p.known);
}

TEST_CASE("problem codes: user or firmware disabling is info, not a problem") {
    for (std::uint32_t code : {22u, 29u, 45u, 47u, 21u, 46u}) {
        const ProblemInfo p = describeProblem(code);
        CHECK(p.status == Status::Info);
        CHECK(!p.name.empty() && !p.explanation.empty());
    }
    CHECK(describeProblem(22).name == L"The device is disabled");
}

TEST_CASE("problem codes: devices Windows says do not work are confirmed") {
    for (std::uint32_t code : {1u, 10u, 12u, 18u, 31u, 37u, 39u, 43u, 48u, 52u}) {
        const ProblemInfo p = describeProblem(code);
        CHECK(p.status == Status::Confirmed);
        CHECK(!p.advice.empty());
    }
}

TEST_CASE("problem codes: incomplete or possibly transient situations are possible") {
    for (std::uint32_t code : {3u, 14u, 24u, 32u, 41u, 42u, 44u, 54u}) CHECK(describeProblem(code).status == Status::Possible);
}

TEST_CASE("problem codes: 28 is the no-driver kind and is only possible") {
    const ProblemInfo p = describeProblem(28);
    CHECK(p.kind == ProblemKind::NoDriver && p.status == Status::Possible);
    CHECK(describeProblem(10).kind == ProblemKind::Other);
}

TEST_CASE("problem codes: unknown codes are possible, say so, and carry the number") {
    const ProblemInfo p = describeProblem(777);
    CHECK(!p.known && p.status == Status::Possible && p.kind == ProblemKind::Other);
    CHECK(p.name.find(L"777") != std::wstring::npos);
    CHECK(p.explanation.find(L"no description") != std::wstring::npos);
}

TEST_CASE("problem codes: the table has no duplicates and every entry is complete") {
    for (std::uint32_t code = 1; code < 80; ++code) {
        const ProblemInfo p = describeProblem(code);
        CHECK(p.code == code && !p.name.empty() && !p.explanation.empty() && !p.advice.empty());
        CHECK(p.status != Status::Ok && p.status != Status::Unavailable);
    }
}
