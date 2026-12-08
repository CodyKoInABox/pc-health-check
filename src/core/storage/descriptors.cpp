#include "core/storage/descriptors.h"

#include "core/storage/byte_reader.h"
#include "core/text.h"

namespace pchc::storage {
namespace {

std::optional<std::wstring> cString(std::span<const std::uint8_t> bytes, std::uint32_t offset) {
    if (offset == 0 || offset == 0xFFFF'FFFFu || offset >= bytes.size()) return std::nullopt;
    std::wstring s;
    for (std::size_t i = offset; i < bytes.size() && bytes[i] != 0; ++i)
        s.push_back(bytes[i] >= 0x20 && bytes[i] < 0x7F ? static_cast<wchar_t>(bytes[i]) : L'?');
    std::wstring t(trim(s));
    if (t.empty()) return std::nullopt;
    return t;
}

}  // namespace

std::wstring busTypeName(std::uint32_t busType) {
    static constexpr const wchar_t* kNames[] = {
        L"Unknown", L"SCSI", L"ATAPI", L"ATA", L"IEEE 1394", L"SSA", L"Fibre Channel", L"USB", L"RAID", L"iSCSI",
        L"SAS", L"SATA", L"SD", L"MMC", L"Virtual", L"File-backed virtual", L"Storage Spaces", L"NVMe", L"SCM", L"UFS"};
    if (busType < std::size(kNames)) return kNames[busType];
    return L"Unknown (" + hex(busType, 2) + L")";
}

Result<DeviceDescriptor> parseDeviceDescriptor(std::span<const std::uint8_t> bytes) {
    const ByteReader r(bytes);
    if (!r.has(0, DeviceDescriptor::kFixedSize))
        return Result<DeviceDescriptor>::fail(L"Storage device descriptor is truncated (" +
                                              std::to_wstring(bytes.size()) + L" bytes)");
    // Size is what the driver filled in; never read string bytes past it.
    const std::uint32_t size = *r.u32(4);
    const auto valid = bytes.first(size < bytes.size() ? size : bytes.size());
    if (valid.size() < DeviceDescriptor::kFixedSize)
        return Result<DeviceDescriptor>::fail(L"Storage device descriptor reports an invalid size (" +
                                              std::to_wstring(size) + L" bytes)");
    DeviceDescriptor d;
    d.deviceType = *r.u8(8);
    d.removableMedia = *r.u8(10) != 0;
    d.busType = *r.u32(28);
    d.vendorId = cString(valid, *r.u32(12));
    d.productId = cString(valid, *r.u32(16));
    d.productRevision = cString(valid, *r.u32(20));
    d.serialNumber = cString(valid, *r.u32(24));
    return d;
}

Result<std::span<const std::uint8_t>> protocolDataPayload(std::span<const std::uint8_t> bytes) {
    using R = Result<std::span<const std::uint8_t>>;
    const ByteReader r(bytes);
    if (!r.has(0, 32)) return R::fail(L"Protocol data descriptor is truncated");
    const std::uint32_t offset = *r.u32(24);
    const std::uint32_t length = *r.u32(28);
    if (length == 0) return R::fail(L"The driver returned no protocol data");
    const std::size_t start = kProtocolSpecificDataOffset + std::size_t{offset};
    if (!r.has(start, length)) return R::fail(L"Protocol data lies outside the returned buffer");
    return bytes.subspan(start, length);
}

}  // namespace pchc::storage
