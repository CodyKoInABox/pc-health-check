// Header of a Windows kernel crash dump (MEMORY.DMP or a small memory dump in Minidump\).
//
// Only the fixed-offset fields at the start of DUMP_HEADER32 / DUMP_HEADER64 are read: the
// signature and the bug check code with its four parameters. Nothing else in the dump is
// parsed, so a truncated or foreign file simply fails with a reason.
#pragma once

#include <array>
#include <cstdint>
#include <span>

#include "core/result.h"

namespace pchc::events {

struct DumpHeader {
    bool is64Bit = true;
    std::uint32_t bugcheckCode = 0;
    std::array<std::uint64_t, 4> parameters{};
};

// Bytes needed from the start of the file to decode either header layout.
inline constexpr std::size_t kDumpHeaderBytes = 0x60;

Result<DumpHeader> parseDumpHeader(std::span<const std::uint8_t> bytes);

}  // namespace pchc::events
