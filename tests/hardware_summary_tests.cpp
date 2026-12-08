#include "core/overview/hardware_summary.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::overview;

namespace {

// Raw SMBIOS structure with absolute-offset setters (header at 0..3).
struct Raw {
    SmbiosStructure s;
    Raw(std::uint8_t type, std::size_t length, std::vector<std::string> strings) {
        s.type = type;
        s.data.assign(length, 0);
        s.data[0] = type;
        s.data[1] = static_cast<std::uint8_t>(length);
        s.strings = std::move(strings);
    }
    Raw& u8(std::size_t o, std::uint8_t v) { s.data[o] = v; return *this; }
    Raw& u16(std::size_t o, std::uint16_t v) { s.data[o] = static_cast<std::uint8_t>(v & 0xFF); s.data[o + 1] = static_cast<std::uint8_t>(v >> 8); return *this; }
};

SmbiosStructure cpu(const char* brand, std::uint8_t cores, std::uint8_t threads, std::uint16_t maxMHz, bool populated = true) {
    Raw r(4, 0x30, {"AM4", "AuthenticAMD", brand});
    r.u8(0x04, 1).u8(0x07, 2).u8(0x10, 3).u16(0x14, maxMHz).u8(0x18, populated ? 0x41 : 0x01);
    r.u8(0x23, cores).u8(0x24, cores).u8(0x25, threads);
    return r.s;
}

SmbiosStructure dimm(std::uint16_t sizeMiB, std::uint8_t type, std::uint16_t speed, std::uint16_t configured, bool ecc = false) {
    Raw r(17, 0x5C, {"DIMM_A1"});
    r.u16(0x08, ecc ? 72 : 64).u16(0x0A, 64).u16(0x0C, sizeMiB).u8(0x0E, 0x09).u8(0x10, 1).u8(0x12, type);
    r.u16(0x15, speed).u16(0x20, configured);
    return r.s;
}

SmbiosStructure memArray(std::uint16_t slots) {
    Raw r(16, 0x17, {});
    r.u8(0x04, 3).u8(0x05, 3).u16(0x0D, slots);
    return r.s;
}

SmbiosTable tableOf(std::vector<SmbiosStructure> list) {
    SmbiosTable t;
    t.majorVersion = 3;
    t.minorVersion = 3;
    t.structures = std::move(list);
    return t;
}

}  // namespace

TEST_CASE("CPU: registry names, topology counts, SMBIOS maximum speed") {
    CpuRaw raw;
    raw.brand = std::wstring(L"AMD Ryzen 7 5800X 8-Core Processor           ");
    raw.vendor = std::wstring(L"AuthenticAMD");
    raw.identifier = std::wstring(L"AMD64 Family 25 Model 33 Stepping 2");
    raw.nominalMHz = std::int64_t{3801};
    raw.topology = CpuTopology{1, 8, 16, 0, 0};
    raw.smbios = tableOf({cpu("AMD Ryzen 7 5800X 8-Core Processor", 8, 16, 4700)});
    const CpuSummary s = summarizeCpu(raw);
    CHECK(*s.name.value == L"AMD Ryzen 7 5800X 8-Core Processor" && s.name.source.find(L"Registry") == 0);
    CHECK(*s.vendor.value == L"AuthenticAMD" && *s.identifier.value == L"AMD64 Family 25 Model 33 Stepping 2");
    CHECK(*s.nominalMHz == 3801 && *s.maxMHz == 4700);
    CHECK(*s.sockets == 1 && *s.cores == 8 && *s.threads == 16 && s.countsSource == L"GetLogicalProcessorInformationEx");
    CHECK(!s.hybridLayout);
}

TEST_CASE("CPU: hybrid layout is reported only when both classes exist") {
    CpuRaw raw;
    raw.topology = CpuTopology{1, 14, 20, 6, 8};
    CHECK(summarizeCpu(raw).hybridLayout && *summarizeCpu(raw).hybridLayout == L"6 performance + 8 efficient cores");
    raw.topology = CpuTopology{1, 8, 16, 8, 0};
    CHECK(!summarizeCpu(raw).hybridLayout);
}

TEST_CASE("CPU: without registry or topology, SMBIOS fills in; with nothing, reasons say why") {
    CpuRaw raw;
    raw.brand = Result<std::wstring>::fail(L"key missing");
    raw.topology = Result<CpuTopology>::fail(L"API failed");
    raw.smbios = tableOf({cpu("Intel Xeon", 12, 24, 3600), cpu("Intel Xeon", 12, 24, 3600), cpu("Empty", 0, 0, 0, false)});
    const CpuSummary s = summarizeCpu(raw);
    CHECK(*s.name.value == L"Intel Xeon" && s.name.source == L"SMBIOS processor information");
    CHECK(*s.sockets == 2 && *s.cores == 24 && *s.threads == 48 && s.countsSource == L"SMBIOS processor information");
    CHECK(!s.nominalMHz && s.nominalMHz.error() == L"not collected");  // Never invented from SMBIOS.

    CpuRaw none;
    none.smbios = Result<SmbiosTable>::fail(L"no firmware table");
    none.topology = Result<CpuTopology>::fail(L"API failed");
    const CpuSummary n = summarizeCpu(none);
    CHECK(!n.name.value && !n.cores && !n.maxMHz);
    CHECK(n.cores.error().find(L"API failed") != std::wstring::npos && n.cores.error().find(L"no firmware table") != std::wstring::npos);
}

TEST_CASE("CPU: a clock of 0 MHz is not a clock") {
    CpuRaw raw;
    raw.nominalMHz = std::int64_t{0};
    CHECK(!summarizeCpu(raw).nominalMHz);
}

TEST_CASE("Memory: OS numbers and SMBIOS inventory") {
    MemoryRaw raw;
    raw.status = MemoryStatus{17163091968ull, 8581545984ull, 50, 40ull << 30, 10ull << 30};
    raw.smbios = tableOf({memArray(4), dimm(8192, 0x1A, 3200, 3200), dimm(8192, 0x1A, 3200, 3000), dimm(0, 0x02, 0, 0), dimm(0, 0x02, 0, 0)});
    const MemorySummary m = summarizeMemory(raw);
    CHECK(*m.usableGiB == 16.0 && *m.availableGiB == 8.0 && *m.loadPercent == 50);
    CHECK(*m.installedGiB == 16.0 && *m.slotsTotal == 4 && *m.slotsPopulated == 2);
    CHECK(*m.type == L"DDR4" && *m.speed == L"3200 and 3000 MT/s (mixed)");
    CHECK(m.ecc && *m.ecc == false);
    CHECK(*m.commitPercent == 75.0);          // 30 of 40 GiB committed.
    CHECK(*m.ratedMTs == 3200 && *m.configuredMTs == 3000);  // Slowest module sets the pace.
}

TEST_CASE("Memory: rated/configured speed facts are all-or-nothing and commit needs a limit") {
    MemoryRaw raw;
    raw.status = MemoryStatus{8ull << 30, 4ull << 30, 40, 0, 0};
    raw.smbios = tableOf({dimm(8192, 0x1A, 3200, 0), dimm(8192, 0x1A, 3200, 3200)});  // One module lacks the configured speed.
    const MemorySummary m = summarizeMemory(raw);
    CHECK(*m.ratedMTs == 3200);
    CHECK(!m.configuredMTs && m.configuredMTs.error().find(L"1 of 2") != std::wstring::npos);
    CHECK(!m.commitPercent && m.commitPercent.error().find(L"commit limit") != std::wstring::npos);
    raw.status = MemoryStatus{8ull << 30, 4ull << 30, 40, 10, 20};  // Available above the limit: inconsistent.
    CHECK(!summarizeMemory(raw).commitPercent);
}

TEST_CASE("Memory: ECC, mixed types and unknown module sizes") {
    MemoryRaw raw;
    raw.smbios = tableOf({dimm(16384, 0x1A, 2666, 2666, true), dimm(16384, 0x22, 4800, 4800)});
    MemorySummary m = summarizeMemory(raw);
    CHECK(!m.usableGiB && m.usableGiB.error() == L"not collected");
    CHECK(*m.type == L"Mixed: DDR4 and DDR5" && *m.ecc == true && *m.slotsTotal == 2);

    Raw unknownSize(17, 0x5C, {"DIMM"});
    unknownSize.u16(0x0C, 0xFFFF);
    raw.smbios = tableOf({dimm(8192, 0x1A, 3200, 3200), unknownSize.s});
    m = summarizeMemory(raw);
    CHECK(!m.installedGiB && !m.slotsPopulated);
}

TEST_CASE("Memory: SMBIOS unreadable or empty leaves every inventory field unavailable") {
    MemoryRaw raw;
    raw.status = MemoryStatus{8ull << 30, 4ull << 30, 40, 0, 0};
    raw.smbios = Result<SmbiosTable>::fail(L"firmware table unreadable");
    MemorySummary m = summarizeMemory(raw);
    CHECK(*m.usableGiB == 8.0);
    CHECK(!m.installedGiB && !m.type && !m.speed && !m.ecc && !m.slotsTotal);
    CHECK(m.type.error() == L"firmware table unreadable");
    raw.smbios = tableOf({});
    m = summarizeMemory(raw);
    CHECK(!m.installedGiB && m.installedGiB.error().find(L"no memory device") != std::wstring::npos);
}
