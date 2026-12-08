#include "core/memory/channels.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::memory;

namespace {
SmbiosMemoryDevice dimm(const wchar_t* dev, const wchar_t* bank, const wchar_t* form = L"DIMM") {
    SmbiosMemoryDevice d;
    d.deviceLocator = dev;
    d.bankLocator = bank;
    d.formFactor = form;
    d.populated = true;
    return d;
}
std::wstring ch(const wchar_t* dev, const wchar_t* bank) { return channelOf(dev, bank).value_or(L"?"); }
}  // namespace

TEST_CASE("channels: common board naming schemes") {
    CHECK(ch(L"ChannelA-DIMM0", L"BANK 0") == L"A");               // Intel reference boards
    CHECK(ch(L"ChannelB-DIMM1", L"BANK 3") == L"B");
    CHECK(ch(L"Controller1-ChannelA-DIMM0", L"BANK 0") == L"P1-A");
    CHECK(ch(L"Controller0-ChannelB-DIMM0", L"BANK 2") == L"B");  // The first controller is left out.
    CHECK(ch(L"DIMM_A1", L"BANK 0") == L"A");                       // ASUS / MSI
    CHECK(ch(L"DIMM_B2", L"BANK 3") == L"B");
    CHECK(ch(L"DDR4_A1", L"BANK 0") == L"A");                       // Gigabyte
    CHECK(ch(L"DIMM 0", L"P0 CHANNEL A") == L"A");                  // AMD AGESA
    CHECK(ch(L"DIMM 1", L"P0 CHANNEL B") == L"B");
    CHECK(ch(L"DIMM 0", L"P1 CHANNEL A") == L"P1-A");
    CHECK(ch(L"A1", L"") == L"A");
    CHECK(ch(L"ChannelA-DIMM0", L"P1 BANK0") == L"P1-A");
}

TEST_CASE("channels: names that identify nothing give no answer") {
    CHECK(!channelOf(L"DIMM1", L"BANK 0"));
    CHECK(!channelOf(L"DIMM 2", L"BANK 2"));
    CHECK(!channelOf(L"Bottom-Slot 1(left)", L"BANK 0"));
    CHECK(!channelOf(L"SODIMM", L""));
    CHECK(!channelOf(L"", L""));
    CHECK(!channelOf(L"XMM1", L"Not Specified"));
}

TEST_CASE("channels: dual channel, single channel and free slots") {
    const auto dual = inferChannels({dimm(L"DIMM_A2", L"BANK 1"), dimm(L"DIMM_B2", L"BANK 3")}, 4);
    CHECK(dual && dual->channels.size() == 2 && describeLayout(*dual) == L"Dual channel likely (channels A, B)");
    CHECK(!singleChannelWithFreeSlots(*dual));

    const auto same = inferChannels({dimm(L"DIMM_A1", L"BANK 0"), dimm(L"DIMM_A2", L"BANK 1")}, 4);
    CHECK(same && describeLayout(*same) == L"Single channel likely (channels A)" && singleChannelWithFreeSlots(*same));

    const auto one = inferChannels({dimm(L"DIMM1", L"BANK 0")}, 2);  // Unnamed slot, but one module.
    CHECK(one && describeLayout(*one) == L"Single channel (one module)" && singleChannelWithFreeSlots(*one));
    const auto full = inferChannels({dimm(L"DIMM1", L"BANK 0")}, 1);
    CHECK(full && !singleChannelWithFreeSlots(*full));
}

TEST_CASE("channels: soldered memory and unnamed slots are unavailable with a reason") {
    const auto soldered = inferChannels({dimm(L"Onboard", L"BANK 0", L"Row of chips")}, 1);
    CHECK(!soldered && soldered.error().find(L"Row of chips") != std::wstring::npos);
    const auto unnamed = inferChannels({dimm(L"DIMM1", L"BANK 0"), dimm(L"DIMM2", L"BANK 2")}, 2);
    CHECK(!unnamed && unnamed.error().find(L"DIMM1") != std::wstring::npos);
    CHECK(!inferChannels({}, 2));
}
