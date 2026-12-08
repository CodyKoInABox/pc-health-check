#include "core/gpu/pci.h"
#include "test_support.h"

using namespace pchc::gpu;

TEST_CASE("gpu pci: hardware ids") {
    const auto full = parsePciHardwareId(L"PCI\\VEN_10DE&DEV_2503&SUBSYS_397D1462&REV_A1");
    CHECK(full && full->vendorId == 0x10DE && full->deviceId == 0x2503);
    CHECK(full && full->subsystemId == 0x397D1462u && full->revision == 0xA1u);
    const auto shortId = parsePciHardwareId(L"pci\\ven_8086&dev_9a49");
    CHECK(shortId && shortId->vendorId == 0x8086 && !shortId->subsystemId && !shortId->revision);
    CHECK(!parsePciHardwareId(L"USB\\VID_046D&PID_C52B"));
    CHECK(!parsePciHardwareId(L"PCI\\VEN_10DE"));
    CHECK(!parsePciHardwareId(L"PCI\\VEN_10ZE&DEV_2503"));
    CHECK(!parsePciHardwareId(L""));
}

TEST_CASE("gpu pci: vendor and link speed names") {
    CHECK(vendorName(0x10DE) == L"NVIDIA" && vendorName(0x1002) == L"AMD" && vendorName(0x8086) == L"Intel");
    CHECK(vendorName(0xABCD) == L"Vendor 0xABCD");
    CHECK(pcieGenerationName(4) == L"PCIe 4.0 (16 GT/s)");
    CHECK(pcieGenerationName(1) == L"PCIe 1.x (2.5 GT/s)");
    CHECK(pcieGenerationName(9) == L"Unknown (9)");
}
