#include <vector>

#include "core/storage/nvme.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::storage;
using Bytes = std::vector<std::uint8_t>;

namespace {

void put(Bytes& b, std::size_t off, std::uint64_t v, std::size_t width) {
    for (std::size_t i = 0; i < width; ++i) b.at(off + i) = static_cast<std::uint8_t>(v >> (8 * i));
}

Bytes sampleHealthLog() {
    Bytes b(512, 0);
    b[0] = kCriticalWarningSpare | kCriticalWarningReadOnly;
    put(b, 1, 310, 2);  // 37 C
    b[3] = 9;           // Available spare 9 %
    b[4] = 10;          // Threshold 10 %
    b[5] = 104;         // Percentage used (may exceed 100)
    b[6] = 0x01;
    put(b, 32, 123'456'789, 8);
    put(b, 48, 987'654'321, 8);
    put(b, 64, 11, 8);
    put(b, 80, 22, 8);
    put(b, 96, 33, 8);
    put(b, 112, 1'234, 8);
    put(b, 128, 20'000, 8);
    put(b, 144, 45, 8);
    put(b, 160, 3, 8);
    put(b, 176, 17, 8);
    put(b, 192, 60, 4);
    put(b, 196, 2, 4);
    put(b, 200, 305, 2);  // Sensor 1
    put(b, 202, 330, 2);  // Sensor 2; sensors 3-8 not implemented (0)
    return b;
}

}  // namespace

TEST_CASE("nvme health log: every field at its spec offset") {
    const Bytes b = sampleHealthLog();
    const auto r = parseNvmeHealthLog(b);
    CHECK(r.ok());
    if (!r) return;
    const NvmeHealthLog& h = *r;
    CHECK(h.criticalWarning == (kCriticalWarningSpare | kCriticalWarningReadOnly));
    CHECK(h.compositeTemperatureK == 310 && kelvinToCelsius(h.compositeTemperatureK) == 37);
    CHECK(h.availableSparePct == 9 && h.availableSpareThresholdPct == 10);
    CHECK(h.percentageUsed == 104);
    CHECK(h.enduranceGroupWarning == 1);
    CHECK(h.dataUnitsRead.low == 123'456'789 && h.dataUnitsRead.high == 0);
    CHECK(h.dataUnitsWritten.low == 987'654'321);
    CHECK(h.hostReadCommands.low == 11 && h.hostWriteCommands.low == 22 && h.controllerBusyMinutes.low == 33);
    CHECK(h.powerCycles.low == 1'234 && h.powerOnHours.low == 20'000 && h.unsafeShutdowns.low == 45);
    CHECK(h.mediaErrors.low == 3 && h.errorLogEntries.low == 17);
    CHECK(h.warningTempMinutes == 60 && h.criticalTempMinutes == 2);
    CHECK(h.sensorK[0] == 305 && h.sensorK[1] == 330 && h.sensorK[2] == 0 && h.sensorK[7] == 0);
}

TEST_CASE("nvme health log: truncated buffers fail with a reason, never a partial log") {
    const Bytes b = sampleHealthLog();
    for (std::size_t n : {std::size_t{0}, std::size_t{1}, std::size_t{200}, std::size_t{511}}) {
        const auto r = parseNvmeHealthLog(std::span<const std::uint8_t>(b.data(), n));
        CHECK(!r.ok());
        CHECK(r.error().find(L"truncated") != std::wstring::npos);
    }
    CHECK(parseNvmeHealthLog(std::span<const std::uint8_t>(b.data(), 512)).ok());
    Bytes longer = b;
    longer.resize(4096, 0xEE);  // Extra bytes beyond the log are ignored.
    CHECK(parseNvmeHealthLog(longer).ok() && parseNvmeHealthLog(longer)->powerOnHours.low == 20'000);
}

TEST_CASE("nvme health log: 128-bit counters keep their high half") {
    Bytes b(512, 0);
    put(b, 128, 0xFFFF'FFFF'FFFF'FFFFull, 8);
    put(b, 136, 1, 8);
    const auto r = parseNvmeHealthLog(b);
    CHECK(r.ok());
    CHECK(r->powerOnHours.high == 1 && r->powerOnHours.low == 0xFFFF'FFFF'FFFF'FFFFull);
    CHECK(!r->powerOnHours.fitsInt64());
    CHECK(r->powerOnHours.approx() > 3.6e19);
    CHECK((U128{0x7FFF'FFFF'FFFF'FFFFull, 0}.fitsInt64()));
    CHECK(!(U128{0x8000'0000'0000'0000ull, 0}.fitsInt64()));
}

TEST_CASE("kelvin: zero means not reported") {
    CHECK(!kelvinToCelsius(0).has_value());
    CHECK(kelvinToCelsius(273) == 0);
    CHECK(kelvinToCelsius(358) == 85);
    CHECK(kelvinToCelsius(200) == -73);
}

namespace {
Bytes sampleIdentify() {
    Bytes b(4096, 0);
    put(b, 0, 0x144D, 2);
    const std::string sn = "S5GXNF0R123456      ";
    const std::string mn = "Samsung SSD 980 1TB                     ";
    const std::string fr = "3B4QFXO7";
    std::copy(sn.begin(), sn.end(), b.begin() + 4);
    std::copy(mn.begin(), mn.end(), b.begin() + 24);
    std::copy(fr.begin(), fr.end(), b.begin() + 64);
    put(b, 266, 355, 2);  // WCTEMP 82 C
    put(b, 268, 358, 2);  // CCTEMP 85 C
    return b;
}
}  // namespace

TEST_CASE("nvme identify controller: strings trimmed, temperature limits read") {
    const auto r = parseNvmeIdentifyController(sampleIdentify());
    CHECK(r.ok());
    if (!r) return;
    CHECK(r->pciVendorId == 0x144D);
    CHECK(r->serialNumber == L"S5GXNF0R123456");
    CHECK(r->modelNumber == L"Samsung SSD 980 1TB");
    CHECK(r->firmwareRevision == L"3B4QFXO7");
    CHECK(kelvinToCelsius(r->warningTempK) == 82 && kelvinToCelsius(r->criticalTempK) == 85);
}

TEST_CASE("nvme identify controller: truncation and garbage bytes") {
    const Bytes b = sampleIdentify();
    CHECK(!parseNvmeIdentifyController(std::span<const std::uint8_t>(b.data(), 269)).ok());
    CHECK(parseNvmeIdentifyController(std::span<const std::uint8_t>(b.data(), 270)).ok());
    CHECK(!parseNvmeIdentifyController({}).ok());
    Bytes g = b;
    g[24] = 0x01;
    g[25] = 0xFF;
    CHECK(parseNvmeIdentifyController(g)->modelNumber.rfind(L"??msung", 0) == 0);
    Bytes z(4096, 0);
    const auto empty = parseNvmeIdentifyController(z);
    CHECK(empty.ok() && empty->modelNumber.empty() && empty->warningTempK == 0);
}

namespace {
// What one real PC (two Samsung 980 1TB, standard user) got back for a device-level CNS 01h
// query: the Identify Namespace structure. NSZE/NCAP/NUSE fill bytes 0-23, so the "serial" is
// empty; NSFEAT at byte 24 and NPWG at byte 64 decode to a model and firmware of "?", and the
// bytes where WCTEMP/CCTEMP would be are 0. Values are representative, not copied.
Bytes identifyNamespaceLike() {
    Bytes b(4096, 0);
    put(b, 0, 1'953'525'168, 8);   // NSZE (512-byte blocks of 1 TB)
    put(b, 8, 1'953'525'168, 8);   // NCAP
    put(b, 16, 1'200'000'000, 8);  // NUSE
    b[24] = 0x1A;                  // NSFEAT
    b[64] = 0x07;                  // NPWG
    return b;
}
}  // namespace

TEST_CASE("nvme identify controller: other Identify data is recognised and refused") {
    const Bytes ns = identifyNamespaceLike();
    const auto parsed = parseNvmeIdentifyController(ns);
    CHECK(parsed.ok() && parsed->modelNumber == L"?" && parsed->firmwareRevision == L"?");  // The symptom.
    CHECK(!looksLikeIdentifyController(ns));
    CHECK(looksLikeIdentifyController(sampleIdentify()));
}

TEST_CASE("nvme identify controller: plausibility of the string fields") {
    Bytes nulPadded = sampleIdentify();
    for (std::size_t i = 24 + 19; i < 64; ++i) nulPadded[i] = 0;  // "Samsung SSD 980 1TB" then NULs
    CHECK(looksLikeIdentifyController(nulPadded));
    Bytes blankModel = sampleIdentify();
    for (std::size_t i = 24; i < 64; ++i) blankModel[i] = ' ';
    CHECK(!looksLikeIdentifyController(blankModel));
    Bytes textAfterNul = sampleIdentify();
    textAfterNul[30] = 0;  // "Samsun\0SSD..."
    CHECK(!looksLikeIdentifyController(textAfterNul));
    Bytes binarySerial = sampleIdentify();
    binarySerial[5] = 0x90;
    CHECK(!looksLikeIdentifyController(binarySerial));
    CHECK(!looksLikeIdentifyController(Bytes(4096, 0)));
    const Bytes full = sampleIdentify();
    CHECK(!looksLikeIdentifyController(std::span<const std::uint8_t>(full.data(), 100)));
}
