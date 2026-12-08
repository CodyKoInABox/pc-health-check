#include "core/memory/channels.h"

#include <algorithm>
#include <cwctype>

namespace pchc::memory {
namespace {

std::wstring upper(std::wstring_view s) {
    std::wstring out(s);
    for (wchar_t& c : out) c = static_cast<wchar_t>(std::towupper(c));
    return out;
}

bool isSep(wchar_t c) { return c == L' ' || c == L'_' || c == L'-'; }
bool isWordChar(wchar_t c) { return std::iswalnum(c) != 0; }

// The character after `token` (skipping separators), when it is a channel letter A-H or digit
// and stands alone or is followed by a slot digit / separator.
std::optional<wchar_t> afterToken(const std::wstring& s, std::wstring_view token, bool letterNeedsSlotDigit) {
    for (std::size_t at = s.find(token); at != std::wstring::npos; at = s.find(token, at + 1)) {
        if (at > 0 && std::iswalpha(s[at - 1])) continue;  // Part of a longer word.
        std::size_t i = at + token.size();
        while (i < s.size() && isSep(s[i])) ++i;
        if (i >= s.size()) continue;
        const wchar_t c = s[i];
        const wchar_t next = i + 1 < s.size() ? s[i + 1] : L'\0';
        if (c >= L'A' && c <= L'H') {
            if (letterNeedsSlotDigit ? std::iswdigit(next) != 0 : !std::iswalpha(next)) return c;
        } else if (!letterNeedsSlotDigit && std::iswdigit(c) && !isWordChar(next)) {
            return c;
        }
    }
    return std::nullopt;
}

std::wstring controllerDigit(const std::wstring& s);

// Socket / memory controller qualifier: "CONTROLLER1", "P1 ", "CPU1", "NODE1". The first one
// (0) is left out so single-socket names stay short; "A" and "P1-A" remain distinct.
std::wstring controllerOf(const std::wstring& s) {
    const std::wstring c = controllerDigit(s);
    return c == L"0" ? L"" : c;
}

std::wstring controllerDigit(const std::wstring& s) {
    for (std::wstring_view token : {L"CONTROLLER", L"CPU", L"NODE"}) {
        const std::size_t at = s.find(token);
        if (at != std::wstring::npos && at + token.size() < s.size() && std::iswdigit(s[at + token.size()]))
            return std::wstring(1, s[at + token.size()]);
    }
    if (s.size() >= 3 && s[0] == L'P' && std::iswdigit(s[1]) && isSep(s[2])) return std::wstring(1, s[1]);
    return L"";
}

std::optional<std::wstring> channelIn(const std::wstring& s) {
    std::optional<wchar_t> ch = afterToken(s, L"CHANNEL", false);
    if (!ch) ch = afterToken(s, L"DIMM", true);  // DIMM_A1, DIMMA2
    if (!ch) ch = afterToken(s, L"DDR4", true);  // DDR4_A1
    if (!ch) ch = afterToken(s, L"DDR5", true);
    if (!ch && s.size() == 2 && s[0] >= L'A' && s[0] <= L'H' && std::iswdigit(s[1])) ch = s[0];  // "A1"
    if (!ch) return std::nullopt;
    const std::wstring controller = controllerOf(s);
    return (controller.empty() ? L"" : L"P" + controller + L"-") + std::wstring(1, *ch);
}

}  // namespace

std::optional<std::wstring> channelOf(std::wstring_view deviceLocator, std::wstring_view bankLocator) {
    const std::wstring dev = upper(deviceLocator), bank = upper(bankLocator);
    if (auto c = channelIn(dev)) {
        // "ChannelA-DIMM0" with bank "P1 ..." still needs the socket from the bank.
        if (c->find(L'-') == std::wstring::npos) {
            const std::wstring controller = controllerOf(bank);
            if (!controller.empty()) return L"P" + controller + L"-" + *c;
        }
        return c;
    }
    return channelIn(bank);  // "P0 CHANNEL A" (AMD boards put it in the bank locator).
}

Result<ChannelLayout> inferChannels(const std::vector<SmbiosMemoryDevice>& populated, unsigned slots) {
    ChannelLayout l;
    l.modules = static_cast<unsigned>(populated.size());
    l.slots = std::max(slots, l.modules);
    if (populated.empty()) return Result<ChannelLayout>::fail(L"the firmware reports no populated memory module");
    for (const SmbiosMemoryDevice& d : populated)
        if (d.formFactor != L"DIMM" && d.formFactor != L"SODIMM")
            return Result<ChannelLayout>::fail(L"the memory is not on removable modules (form factor \"" + d.formFactor +
                                               L"\"), so SMBIOS does not describe its channels");
    if (l.modules == 1) return l;  // One module can only be in one channel, whatever the slot is called.
    for (const SmbiosMemoryDevice& d : populated) {
        const auto c = channelOf(d.deviceLocator.value_or(L""), d.bankLocator.value_or(L""));
        if (!c)
            return Result<ChannelLayout>::fail(L"the slot names (\"" + d.deviceLocator.value_or(L"") + L"\" / \"" +
                                               d.bankLocator.value_or(L"") + L"\") do not identify the channel");
        if (std::find(l.channels.begin(), l.channels.end(), *c) == l.channels.end()) l.channels.push_back(*c);
    }
    std::sort(l.channels.begin(), l.channels.end());
    return l;
}

std::wstring describeLayout(const ChannelLayout& l) {
    if (l.modules == 1) return L"Single channel (one module)";
    std::wstring list;
    for (const std::wstring& c : l.channels) list += (list.empty() ? L"" : L", ") + c;
    const std::size_t n = l.channels.size();
    const wchar_t* name = n == 1 ? L"Single" : n == 2 ? L"Dual" : n == 3 ? L"Triple" : n == 4 ? L"Quad" : L"Multi";
    return std::wstring(name) + L" channel likely (channels " + list + L")";
}

bool singleChannelWithFreeSlots(const ChannelLayout& l) {
    const bool single = l.modules == 1 || l.channels.size() == 1;
    return single && l.slots > l.modules;
}

}  // namespace pchc::memory
