#include "core/storage/identity.h"
#include "test_support.h"

using namespace pchc::storage;

TEST_CASE("serials are masked to their last four characters") {
    CHECK(maskSerial(L"S5GXNF0R123456") == L"**********3456");
    CHECK(maskSerial(L"1234567") == L"***4567");
    CHECK(maskSerial(L"123456") == L"******");
    CHECK(maskSerial(L"") == L"");
}

TEST_CASE("disk ids are stable, distinct and do not contain the serial") {
    const std::wstring a = stableDiskId(L"Samsung SSD 980 1TB", L"S5GXNF0R123456", 0);
    CHECK(a == stableDiskId(L"Samsung SSD 980 1TB", L"S5GXNF0R123456", 3));  // Disk number does not matter.
    CHECK(a != stableDiskId(L"Samsung SSD 980 1TB", L"S5GXNF0R123457", 0));
    CHECK(a.rfind(L"storage/disk-", 0) == 0 && a.size() == 13 + 16);
    CHECK(a.find(L"S5GX") == std::wstring::npos);
    CHECK(stableDiskId(L"FNV", L"", 2) == L"storage/disk2");
    // Known FNV-1a 64 vector: "a" -> af63dc4c8601ec8c. Here the input is "\na" (empty model).
    CHECK(stableDiskId(L"", L"a", 0) == L"storage/disk-" + std::wstring(L"08546307b5081774"));
}
