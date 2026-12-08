#include "core/storage/identity.h"

#include "core/text.h"

namespace pchc::storage {

std::wstring maskSerial(std::wstring_view serial) {
    constexpr std::size_t kVisible = 4;
    if (serial.size() <= 6) return std::wstring(serial.size(), L'*');
    std::wstring out(serial.size() - kVisible, L'*');
    out.append(serial.substr(serial.size() - kVisible));
    return out;
}

std::wstring stableDiskId(std::wstring_view model, std::wstring_view serial, std::uint32_t diskNumber) {
    if (serial.empty()) return L"storage/disk" + std::to_wstring(diskNumber);
    std::string key = wideToUtf8(model);
    key.push_back('\n');
    key += wideToUtf8(serial);
    std::uint64_t h = 0xcbf29ce484222325ull;  // FNV-1a 64 offset basis
    for (unsigned char c : key) {
        h ^= c;
        h *= 0x100000001b3ull;  // FNV prime
    }
    static constexpr wchar_t kDigits[] = L"0123456789abcdef";
    std::wstring id = L"storage/disk-";
    for (int shift = 60; shift >= 0; shift -= 4) id.push_back(kDigits[(h >> shift) & 0xF]);
    return id;
}

}  // namespace pchc::storage
