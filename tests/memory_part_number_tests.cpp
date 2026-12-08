#include "core/memory/part_number.h"
#include "test_support.h"

using namespace pchc::memory;

TEST_CASE("memory part numbers: documented kit naming schemes give the kit speed") {
    CHECK(kitSpeedFromPartNumber(L"KHX2933C15D4/8GX") == 2933u);  // The real PC's modules.
    CHECK(kitSpeedFromPartNumber(L"KHX3200C16D4/16GX") == 3200u);
    CHECK(kitSpeedFromPartNumber(L"KF432C16BB/8") == 3200u);
    CHECK(kitSpeedFromPartNumber(L"KF426C16BB/16") == 2666u);
    CHECK(kitSpeedFromPartNumber(L"KF556C40-32") == 5600u);
    CHECK(kitSpeedFromPartNumber(L"F4-3200C16-8GVKB") == 3200u);
    CHECK(kitSpeedFromPartNumber(L"F5-6000J3636F16G") == 6000u);
    CHECK(kitSpeedFromPartNumber(L"CMK16GX4M2B3200C16") == 3200u);
    CHECK(kitSpeedFromPartNumber(L"CMW32GX4M2E3600C18") == 3600u);
    CHECK(kitSpeedFromPartNumber(L"CMK32GX5M2B5200C40") == 5200u);
    CHECK(kitSpeedFromPartNumber(L"BL2K8G32C16U4B") == 3200u);
    CHECK(kitSpeedFromPartNumber(L"TF3D416G3200HC16FDC01") == 3200u);
    CHECK(kitSpeedFromPartNumber(L"  khx2933c15d4/8gx  ") == 2933u);  // SMBIOS pads and cases vary.
}

TEST_CASE("memory part numbers: anything else is not guessed") {
    CHECK(!kitSpeedFromPartNumber(L""));
    CHECK(!kitSpeedFromPartNumber(L"M378A1K43CB2-CTD"));  // Samsung JEDEC module: no profile in the name.
    CHECK(!kitSpeedFromPartNumber(L"CT16G4DFRA32A"));     // Crucial JEDEC.
    CHECK(!kitSpeedFromPartNumber(L"9905702-017.A00G"));  // Kingston OEM.
    CHECK(!kitSpeedFromPartNumber(L"BLS8G4D26BFSE"));     // Ballistix Sport: different scheme, not decoded.
    CHECK(!kitSpeedFromPartNumber(L"KHX29"));
    CHECK(!kitSpeedFromPartNumber(L"F4-0800C16"));        // Implausible speed.
    CHECK(!kitSpeedFromPartNumber(L"CMX4M"));
}
