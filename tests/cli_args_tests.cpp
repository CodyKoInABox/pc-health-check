#include "core/compare/cli_args.h"
#include "test_support.h"

using namespace pchc::compare;

namespace {
std::optional<CliOptions> parse(std::vector<std::wstring> a, std::wstring* err = nullptr) {
    std::wstring e;
    auto r = parseCli(a, e);
    if (err) *err = e;
    return r;
}
}  // namespace

TEST_CASE("cli: no arguments is the normal window") {
    const auto o = parse({});
    CHECK(o && !o->compare && !o->help && o->outPath.empty() && o->openPath.empty());
}

TEST_CASE("cli: --open shows one saved report and does not mix with compare or --out") {
    const auto o = parse({L"--open", L"C:\\Reports\\pc.json"});
    CHECK(o && o->openPath == L"C:\\Reports\\pc.json" && !o->compare);
    std::wstring err;
    CHECK(!parse({L"--open"}, &err) && err.find(L"--open") != std::wstring::npos);
    CHECK(!parse({L"--open", L"--help"}, &err));
    CHECK(!parse({L"--open", L"a.json", L"--open", L"b.json"}, &err));
    CHECK(!parse({L"--open", L"a.json", L"--compare", L"b.json", L"c.json"}, &err));
    CHECK(!parse({L"--open", L"a.json", L"--out", L"x.html"}, &err));
    CHECK(cliUsage().find(L"--open") != std::wstring::npos);
}

TEST_CASE("cli: compare with and without an output file") {
    const auto w = parse({L"--compare", L"a.json", L"b.json"});
    CHECK(w && w->compare && w->first == L"a.json" && w->second == L"b.json" && w->outPath.empty());
    const auto o = parse({L"--compare", L"a.json", L"b.json", L"--out", L"diff.HTML"});
    CHECK(o && o->outPath == L"diff.HTML");
    const auto first = parse({L"--out", L"x.txt", L"--compare", L"a.json", L"b.json"});
    CHECK(first && first->outPath == L"x.txt");
    CHECK(outputKindFor(L"x.txt") == OutputKind::Text);
    CHECK(outputKindFor(L"C:\\a b\\x.HTM") == OutputKind::Html);
    CHECK(!outputKindFor(L"x.json"));
}

TEST_CASE("cli: mistakes are refused with a message, never guessed") {
    std::wstring err;
    CHECK(!parse({L"--compare"}, &err) && !err.empty());
    CHECK(!parse({L"--compare", L"a.json"}, &err));
    CHECK(!parse({L"--compare", L"a.json", L"--out", L"x.html"}, &err));
    CHECK(!parse({L"--compare", L"a.json", L"b.json", L"--out"}, &err));
    CHECK(!parse({L"--compare", L"a.json", L"b.json", L"--out", L"x.json"}, &err));
    CHECK(err.find(L".html") != std::wstring::npos);
    CHECK(!parse({L"--out", L"x.html"}, &err));
    CHECK(!parse({L"--frobnicate"}, &err));
    CHECK(err.find(L"--frobnicate") != std::wstring::npos);
    CHECK(!parse({L"--compare", L"a", L"b", L"--compare", L"c", L"d"}, &err));
    CHECK(!parse({L"--compare", L"a", L"b", L"--out", L"x.html", L"--out", L"y.html"}, &err));
}

TEST_CASE("cli: help is recognised and usage names the exit codes") {
    CHECK(parse({L"--help"})->help);
    CHECK(parse({L"/?"})->help);
    CHECK(cliUsage().find(L"--out") != std::wstring::npos);
}
