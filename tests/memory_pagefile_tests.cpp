#include "core/memory/pagefile.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::memory;

TEST_CASE("page file: automatic, system managed, custom and none") {
    const auto a = parsePagingFiles({L"?:\\pagefile.sys"});
    CHECK(a && a->size() == 1 && (*a)[0].sizing == PageFileSizing::AutomaticAllDrives);
    const auto s = parsePagingFiles({L"C:\\pagefile.sys 0 0", L"", L"D:\\pagefile.sys 4096 8192"});
    CHECK(s && s->size() == 2);
    CHECK(describeSetting((*s)[0]) == L"C:\\pagefile.sys, system managed size");
    CHECK((*s)[1].sizing == PageFileSizing::Custom && (*s)[1].initialMB == 4096 && (*s)[1].maximumMB == 8192);
    CHECK(describeSetting((*s)[1]) == L"D:\\pagefile.sys, 4096-8192 MB");
    CHECK(parsePagingFiles({L"C:\\pagefile.sys"})->front().sizing == PageFileSizing::SystemManaged);
    const auto none = parsePagingFiles({L""});
    CHECK(none && none->empty());
    const auto bad = parsePagingFiles({L"C:\\pagefile.sys big 8192"});
    CHECK(!bad && bad.error().find(L"big") != std::wstring::npos);
}
