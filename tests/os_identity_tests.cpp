#include "core/overview/os_identity.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::overview;

namespace {
OsRegistry sampleWin11() {
    OsRegistry r;
    r.productName = std::wstring(L"Windows 10 Pro");  // The registry still says 10 on Windows 11.
    r.editionId = std::wstring(L"Professional");
    r.displayVersion = std::wstring(L"23H2");
    r.buildNumber = std::wstring(L"22631");
    r.ubr = std::int64_t{4317};
    r.installDateUnixS = std::int64_t{1696422896};
    return r;
}
}  // namespace

TEST_CASE("Windows 11 is recognised by build number, not by the stale ProductName") {
    const OsIdentity id = identifyOs(sampleWin11());
    CHECK(id.name && *id.name == L"Windows 11 Pro");
    CHECK(id.version && *id.version == L"23H2");
    CHECK(id.build && *id.build == L"22631.4317" && id.buildNumber && *id.buildNumber == 22631);
    CHECK(id.edition && *id.edition == L"Professional");
    CHECK(id.installUnixMs && *id.installUnixMs == 1696422896000ll);
}

TEST_CASE("Windows 10 keeps its name and falls back to ReleaseId") {
    OsRegistry r = sampleWin11();
    r.buildNumber = std::wstring(L"19045");
    r.displayVersion = Result<std::wstring>::fail(L"does not exist");
    r.releaseId = std::wstring(L"2009");
    const OsIdentity id = identifyOs(r);
    CHECK(id.name && *id.name == L"Windows 10 Pro" && id.version && *id.version == L"2009");
}

TEST_CASE("DisplayVersion wins over ReleaseId when both exist") {
    OsRegistry r = sampleWin11();
    r.releaseId = std::wstring(L"2009");
    CHECK(*identifyOs(r).version == L"23H2");
}

TEST_CASE("missing ProductName: the family is named only when the build proves it") {
    OsRegistry r = sampleWin11();
    r.productName = Result<std::wstring>::fail(L"Access is denied");
    CHECK(*identifyOs(r).name == L"Windows 11");
    r.buildNumber = std::wstring(L"19045");
    CHECK(*identifyOs(r).name == L"Windows 10");
    r.buildNumber = std::wstring(L"7601");
    const OsIdentity old = identifyOs(r);
    CHECK(!old.name && old.name.error().find(L"Access is denied") != std::wstring::npos);
}

TEST_CASE("unreadable pieces stay unavailable with their own reason") {
    OsRegistry r;  // Nothing collected.
    const OsIdentity id = identifyOs(r);
    CHECK(!id.name && !id.edition && !id.version && !id.build && !id.buildNumber && !id.installUnixMs);
    CHECK(id.build.error() == L"not collected");
    OsRegistry partial = sampleWin11();
    partial.ubr = Result<std::int64_t>::fail(L"does not exist");
    CHECK(*identifyOs(partial).build == L"22631");  // Build without revision, no invented ".0".
    partial.buildNumber = std::wstring(L"abc");
    CHECK(!identifyOs(partial).buildNumber && identifyOs(partial).buildNumber.error().find(L"not a number") != std::wstring::npos);
}

TEST_CASE("InstallDate of zero is unknown, not 1970") {
    OsRegistry r = sampleWin11();
    r.installDateUnixS = std::int64_t{0};
    CHECK(!identifyOs(r).installUnixMs);
    r.editionId = std::wstring(L"   ");
    CHECK(!identifyOs(r).edition);
}
