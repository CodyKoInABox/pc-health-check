#include "core/storage/nvme.h"

#include "core/storage/byte_reader.h"
#include "core/text.h"

namespace pchc::storage {
namespace {

U128 u128(const ByteReader& r, std::size_t off) { return U128{*r.u64(off), *r.u64(off + 8)}; }

// ASCII field, space/NUL padded. Non-printable bytes become '?' rather than being dropped,
// so a corrupt field is visible as such.
std::wstring asciiField(const ByteReader& r, std::size_t off, std::size_t len) {
    std::wstring s;
    for (std::uint8_t c : r.bytes(off, len)) {
        if (c == 0) break;
        s.push_back(c >= 0x20 && c < 0x7F ? static_cast<wchar_t>(c) : L'?');
    }
    return std::wstring(trim(s));
}

// Printable ASCII, then only padding (spaces or NULs) to the end of the field.
bool paddedAscii(std::span<const std::uint8_t> field, bool requireText) {
    bool padding = false, text = false;
    for (std::uint8_t c : field) {
        if (c == 0) {
            padding = true;
        } else if (c >= 0x20 && c < 0x7F) {
            if (padding && c != ' ') return false;  // Text after a NUL: not a padded string.
            text = text || c != ' ';
        } else {
            return false;
        }
    }
    return text || !requireText;
}

}  // namespace

std::optional<int> kelvinToCelsius(std::uint16_t kelvin) {
    if (kelvin == 0) return std::nullopt;
    return static_cast<int>(kelvin) - 273;
}

Result<NvmeHealthLog> parseNvmeHealthLog(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < NvmeHealthLog::kSize)
        return Result<NvmeHealthLog>::fail(L"NVMe health log is truncated (" + std::to_wstring(bytes.size()) +
                                           L" of 512 bytes)");
    const ByteReader r(bytes);
    NvmeHealthLog h;
    h.criticalWarning = *r.u8(0);
    h.compositeTemperatureK = *r.u16(1);
    h.availableSparePct = *r.u8(3);
    h.availableSpareThresholdPct = *r.u8(4);
    h.percentageUsed = *r.u8(5);
    h.enduranceGroupWarning = *r.u8(6);
    h.dataUnitsRead = u128(r, 32);
    h.dataUnitsWritten = u128(r, 48);
    h.hostReadCommands = u128(r, 64);
    h.hostWriteCommands = u128(r, 80);
    h.controllerBusyMinutes = u128(r, 96);
    h.powerCycles = u128(r, 112);
    h.powerOnHours = u128(r, 128);
    h.unsafeShutdowns = u128(r, 144);
    h.mediaErrors = u128(r, 160);
    h.errorLogEntries = u128(r, 176);
    h.warningTempMinutes = *r.u32(192);
    h.criticalTempMinutes = *r.u32(196);
    for (std::size_t i = 0; i < h.sensorK.size(); ++i) h.sensorK[i] = *r.u16(200 + 2 * i);
    return h;
}

Result<NvmeIdentifyController> parseNvmeIdentifyController(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < NvmeIdentifyController::kMinParsed)
        return Result<NvmeIdentifyController>::fail(L"NVMe Identify Controller data is truncated (" +
                                                    std::to_wstring(bytes.size()) + L" bytes)");
    const ByteReader r(bytes);
    NvmeIdentifyController id;
    id.pciVendorId = *r.u16(0);
    id.serialNumber = asciiField(r, 4, 20);
    id.modelNumber = asciiField(r, 24, 40);
    id.firmwareRevision = asciiField(r, 64, 8);
    id.warningTempK = *r.u16(266);
    id.criticalTempK = *r.u16(268);
    return id;
}

bool looksLikeIdentifyController(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < NvmeIdentifyController::kMinParsed) return false;
    return paddedAscii(bytes.subspan(4, 20), false) && paddedAscii(bytes.subspan(24, 40), true);
}

}  // namespace pchc::storage
