// Privacy-preserving identity for storage devices.
//
// Reports are meant to be shared (forums, support), so a drive's full serial number is never
// written to a report: it is masked to its last four characters, which is enough to tell two
// drives of the same model apart. The component id used to match a drive across reports is
// derived from model + serial with a one-way hash, so it is stable without exposing the serial.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace pchc::storage {

// "S5GXNF0R123456" -> "**********3456". Serials of 6 characters or fewer are fully masked.
std::wstring maskSerial(std::wstring_view serial);

// "storage/disk-<16 hex digits>" from FNV-1a 64 of "<model>\n<serial>" (UTF-8) when a serial is
// known; otherwise "storage/disk<number>" (stable only while the disk keeps its number).
std::wstring stableDiskId(std::wstring_view model, std::wstring_view serial, std::uint32_t diskNumber);

}  // namespace pchc::storage
