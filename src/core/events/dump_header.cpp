#include "core/events/dump_header.h"

#include <cstring>

namespace pchc::events {
namespace {

std::uint64_t le(std::span<const std::uint8_t> b, std::size_t at, std::size_t n) {
    std::uint64_t v = 0;
    for (std::size_t i = 0; i < n; ++i) v |= std::uint64_t{b[at + i]} << (8 * i);
    return v;
}

bool tag(std::span<const std::uint8_t> b, std::size_t at, const char (&t)[5]) {
    return std::memcmp(b.data() + at, t, 4) == 0;
}

}  // namespace

Result<DumpHeader> parseDumpHeader(std::span<const std::uint8_t> b) {
    if (b.size() < kDumpHeaderBytes) return Result<DumpHeader>::fail(L"File is too short for a crash dump header");
    if (tag(b, 0, "MDMP")) return Result<DumpHeader>::fail(L"User-mode minidump, not a kernel crash dump");
    if (!tag(b, 0, "PAGE")) return Result<DumpHeader>::fail(L"Not a kernel crash dump (no PAGE signature)");
    DumpHeader h;
    if (tag(b, 4, "DU64")) {
        // DUMP_HEADER64: BugCheckCode at 0x38 (ULONG), parameters at 0x40 (4 x ULONG64).
        h.is64Bit = true;
        h.bugcheckCode = static_cast<std::uint32_t>(le(b, 0x38, 4));
        for (std::size_t i = 0; i < 4; ++i) h.parameters[i] = le(b, 0x40 + 8 * i, 8);
    } else if (tag(b, 4, "DUMP")) {
        // DUMP_HEADER32: BugCheckCode at 0x28, parameters at 0x2C (4 x ULONG).
        h.is64Bit = false;
        h.bugcheckCode = static_cast<std::uint32_t>(le(b, 0x28, 4));
        for (std::size_t i = 0; i < 4; ++i) h.parameters[i] = le(b, 0x2C + 4 * i, 4);
    } else {
        return Result<DumpHeader>::fail(L"Unknown crash dump format");
    }
    if (h.bugcheckCode == 0) return Result<DumpHeader>::fail(L"Dump header has no bug check code (incomplete dump)");
    return h;
}

}  // namespace pchc::events
