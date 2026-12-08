#include "core/cpu/cpuid.h"
#include "test_support.h"

using namespace pchc::cpu;

namespace {

std::uint32_t pack(const char* s) {
    std::uint32_t v = 0;
    for (int i = 0; i < 4 && s[i]; ++i) v |= static_cast<std::uint32_t>(static_cast<unsigned char>(s[i])) << (8 * i);
    return v;
}

// Puts a 48-character brand string into leaves 0x80000002..4.
void addBrand(CpuidDump& d, const std::string& brand) {
    std::string b = brand;
    b.resize(48, '\0');
    for (std::uint32_t leaf = 0; leaf < 3; ++leaf) {
        const char* p = b.data() + leaf * 16;
        d.entries.push_back({0x80000002u + leaf, 0, {pack(p), pack(p + 4), pack(p + 8), pack(p + 12)}});
    }
}

CpuidDump intel8700k() {
    CpuidDump d;
    d.entries.push_back({0, 0, {0x16, pack("Genu"), pack("ntel"), pack("ineI")}});
    // CPUID.1 of a Core i7-8700K: signature 0x000906EA; ECX/EDX with SSE..AVX, VMX, no hypervisor.
    d.entries.push_back({1, 0, {0x000906EA, 0, 0x7FFAFBFF, 0xBFEBFBFF}});
    d.entries.push_back({7, 0, {0, 0x029C6FBF, 0, 0}});
    d.entries.push_back({0x16, 0, {3700, 4700, 100, 0}});
    d.entries.push_back({0x80000000u, 0, {0x80000008u, 0, 0, 0}});
    d.entries.push_back({0x80000001u, 0, {0, 0, 0x121, 0x2C100800}});
    addBrand(d, "Intel(R) Core(TM) i7-8700K CPU @ 3.70GHz");
    return d;
}

}  // namespace

TEST_CASE("CPUID: Intel Core i7-8700K decodes vendor, signature, brand and features") {
    const auto info = decodeCpuid(intel8700k());
    CHECK(info.has_value());
    CHECK(info->vendor == L"GenuineIntel");
    CHECK(info->family == 6 && info->model == 158 && info->stepping == 10);
    CHECK(info->brand && *info->brand == L"Intel(R) Core(TM) i7-8700K CPU @ 3.70GHz");
    CHECK(info->x64 && info->virtualizationSupported && !info->hypervisorPresent && !info->hybrid);
    CHECK(info->baseMHz == 3700u && info->maxMHz == 4700u && info->busMHz == 100u);
    auto has = [&](const wchar_t* f) {
        for (const auto& x : info->features)
            if (x == f) return true;
        return false;
    };
    CHECK(has(L"SSE4.2") && has(L"AVX") && has(L"AVX2") && has(L"AES-NI") && has(L"FMA3") && has(L"BMI2"));
    CHECK(!has(L"AVX-512F") && !has(L"SHA") && !has(L"SSE4a"));
}

TEST_CASE("CPUID: AMD family 19h uses the extended family and model fields") {
    CpuidDump d;
    d.entries.push_back({0, 0, {0x10, pack("Auth"), pack("cAMD"), pack("enti")}});
    d.entries.push_back({1, 0, {0x00A20F12, 0, 0x80000000u, 0}});  // Ryzen 7 5800X, hypervisor bit set.
    d.entries.push_back({0x80000001u, 0, {0, 0, 0x4, 0x20000000u}});  // SVM, long mode
    d.entries.push_back({0x40000000u, 0, {0x40000006u, pack("Micr"), pack("osof"), pack("t Hv")}});
    const auto info = decodeCpuid(d);
    CHECK(info->vendor == L"AuthenticAMD");
    CHECK(info->family == 25 && info->model == 33 && info->stepping == 2);
    CHECK(info->virtualizationSupported && info->x64);
    CHECK(info->hypervisorPresent && info->hypervisorVendor == std::wstring(L"Microsoft Hv"));
    CHECK(!info->brand && !info->baseMHz);  // Not read: not invented.
}

TEST_CASE("CPUID: brand padding is trimmed and collapsed, empty dump is nothing") {
    CpuidDump d = intel8700k();
    d.entries.erase(d.entries.end() - 3, d.entries.end());
    addBrand(d, "      Intel(R) Xeon(R)   CPU");
    CHECK(*decodeCpuid(d)->brand == L"Intel(R) Xeon(R) CPU");
    CHECK(!decodeCpuid(CpuidDump{}).has_value());
}

TEST_CASE("CPUID: leaves to read stay within the reported maximum") {
    const auto few = leavesToRead(1, 0x80000001u);
    CHECK(few.size() == 4);  // 0, 1, 0x80000000, 0x80000001
    const auto all = leavesToRead(0x20, 0x80000008u);
    CHECK(all.size() == 9);
}
