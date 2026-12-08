#include <vector>

#include "core/events/dump_header.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::events;

namespace {
std::vector<std::uint8_t> header(const char* sig, const char* valid) {
    std::vector<std::uint8_t> b(0x1000, 0);
    for (int i = 0; i < 4; ++i) {
        b[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(sig[i]);
        b[static_cast<std::size_t>(4 + i)] = static_cast<std::uint8_t>(valid[i]);
    }
    return b;
}
void put(std::vector<std::uint8_t>& b, std::size_t at, std::uint64_t v, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) b[at + i] = static_cast<std::uint8_t>(v >> (8 * i));
}
}  // namespace

TEST_CASE("dump header: 64-bit kernel dump") {
    auto b = header("PAGE", "DU64");
    put(b, 0x38, 0x133, 4);
    put(b, 0x40, 1, 8);
    put(b, 0x48, 0x1E00, 8);
    put(b, 0x58, 0xFFFFF80312345678ull, 8);
    const auto h = parseDumpHeader(b);
    CHECK(h.ok());
    CHECK(h->is64Bit && h->bugcheckCode == 0x133u);
    CHECK(h->parameters[0] == 1 && h->parameters[1] == 0x1E00 && h->parameters[3] == 0xFFFFF80312345678ull);
}

TEST_CASE("dump header: 32-bit kernel dump") {
    auto b = header("PAGE", "DUMP");
    put(b, 0x28, 0xD1, 4);
    put(b, 0x2C, 0x10, 4);
    const auto h = parseDumpHeader(b);
    CHECK(h.ok() && !h->is64Bit && h->bugcheckCode == 0xD1u && h->parameters[0] == 0x10);
}

TEST_CASE("dump header: anything else fails with a reason") {
    CHECK(!parseDumpHeader(std::vector<std::uint8_t>(10, 0)).ok());
    CHECK(!parseDumpHeader(header("MDMP", "\x93\xa7\0\0")).ok());
    CHECK(!parseDumpHeader(header("ABCD", "DU64")).ok());
    CHECK(!parseDumpHeader(header("PAGE", "XXXX")).ok());
    CHECK(!parseDumpHeader(header("PAGE", "DU64")).ok());  // Zero code: dump never completed.
}
