#include "core/cpu/cpuid.h"

#include "core/text.h"

namespace pchc::cpu {
namespace {

std::wstring regsText(std::initializer_list<std::uint32_t> regs) {
    std::string bytes;
    for (std::uint32_t r : regs)
        for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<char>((r >> (8 * i)) & 0xFF));
    std::wstring out;
    for (char c : bytes) {
        if (c == '\0') continue;
        const auto u = static_cast<unsigned char>(c);
        out.push_back(u >= 0x20 && u < 0x7F ? static_cast<wchar_t>(u) : L'?');
    }
    return std::wstring(trim(out));
}

bool bit(std::uint32_t v, int n) { return ((v >> n) & 1u) != 0; }

}  // namespace

const CpuidRegs* CpuidDump::find(std::uint32_t leaf, std::uint32_t subleaf) const {
    for (const CpuidEntry& e : entries)
        if (e.leaf == leaf && e.subleaf == subleaf) return &e.regs;
    return nullptr;
}

std::vector<std::uint32_t> leavesToRead(std::uint32_t maxBasic, std::uint32_t maxExtended) {
    std::vector<std::uint32_t> out{0};
    for (std::uint32_t l : {1u, 7u, 0x16u})
        if (l <= maxBasic) out.push_back(l);
    for (std::uint32_t l = 0x80000000u; l <= 0x80000004u; ++l)
        if (l <= maxExtended) out.push_back(l);
    return out;
}

std::optional<CpuidInfo> decodeCpuid(const CpuidDump& dump) {
    const CpuidRegs* l0 = dump.find(0);
    if (!l0) return std::nullopt;
    CpuidInfo info;
    info.vendor = regsText({l0->ebx, l0->edx, l0->ecx});

    if (const CpuidRegs* l1 = dump.find(1)) {
        const std::uint32_t a = l1->eax;
        info.signature = a;
        const unsigned stepping = a & 0xF, model = (a >> 4) & 0xF, family = (a >> 8) & 0xF;
        const unsigned extModel = (a >> 16) & 0xF, extFamily = (a >> 20) & 0xFF;
        info.stepping = stepping;
        info.family = family == 0xF ? family + extFamily : family;
        info.model = (family == 0x6 || family == 0xF) ? (extModel << 4) + model : model;
        info.virtualizationSupported = bit(l1->ecx, 5);
        info.hypervisorPresent = bit(l1->ecx, 31);

        struct Flag {
            const wchar_t* name;
            std::uint32_t CpuidRegs::*reg;
            int bit;
        };
        static constexpr Flag kLeaf1[] = {
            {L"SSE2", &CpuidRegs::edx, 26},  {L"SSE3", &CpuidRegs::ecx, 0},    {L"SSSE3", &CpuidRegs::ecx, 9},
            {L"SSE4.1", &CpuidRegs::ecx, 19}, {L"SSE4.2", &CpuidRegs::ecx, 20}, {L"POPCNT", &CpuidRegs::ecx, 23},
            {L"AES-NI", &CpuidRegs::ecx, 25}, {L"PCLMULQDQ", &CpuidRegs::ecx, 1}, {L"AVX", &CpuidRegs::ecx, 28},
            {L"FMA3", &CpuidRegs::ecx, 12},   {L"F16C", &CpuidRegs::ecx, 29},   {L"RDRAND", &CpuidRegs::ecx, 30},
        };
        for (const Flag& f : kLeaf1)
            if (bit((*l1).*(f.reg), f.bit)) info.features.emplace_back(f.name);
    }

    if (const CpuidRegs* l7 = dump.find(7, 0)) {
        static constexpr std::pair<const wchar_t*, int> kLeaf7Ebx[] = {
            {L"AVX2", 5}, {L"BMI1", 3}, {L"BMI2", 8}, {L"ADX", 19}, {L"RDSEED", 18}, {L"SHA", 29}, {L"AVX-512F", 16},
        };
        for (const auto& [name, b] : kLeaf7Ebx)
            if (bit(l7->ebx, b)) info.features.emplace_back(name);
        info.hybrid = bit(l7->edx, 15);
    }

    if (const CpuidRegs* e1 = dump.find(0x80000001u)) {
        info.x64 = bit(e1->edx, 29);
        if (bit(e1->ecx, 2)) info.virtualizationSupported = true;  // AMD-V (SVM)
        if (bit(e1->ecx, 6)) info.features.emplace_back(L"SSE4a");
    }

    const CpuidRegs* b2 = dump.find(0x80000002u);
    const CpuidRegs* b3 = dump.find(0x80000003u);
    const CpuidRegs* b4 = dump.find(0x80000004u);
    if (b2 && b3 && b4) {
        std::wstring brand = regsText({b2->eax, b2->ebx, b2->ecx, b2->edx, b3->eax, b3->ebx, b3->ecx, b3->edx, b4->eax,
                                       b4->ebx, b4->ecx, b4->edx});
        // Collapse the padding some vendors put inside the string.
        std::wstring collapsed;
        for (wchar_t c : brand)
            if (!(c == L' ' && !collapsed.empty() && collapsed.back() == L' ')) collapsed.push_back(c);
        if (!collapsed.empty()) info.brand = collapsed;
    }

    if (const CpuidRegs* l16 = dump.find(0x16)) {
        if (const std::uint32_t v = l16->eax & 0xFFFF) info.baseMHz = v;
        if (const std::uint32_t v = l16->ebx & 0xFFFF) info.maxMHz = v;
        if (const std::uint32_t v = l16->ecx & 0xFFFF) info.busMHz = v;
    }

    if (info.hypervisorPresent)
        if (const CpuidRegs* hv = dump.find(0x40000000u)) {
            const std::wstring v = regsText({hv->ebx, hv->ecx, hv->edx});
            if (!v.empty()) info.hypervisorVendor = v;
        }
    return info;
}

}  // namespace pchc::cpu
