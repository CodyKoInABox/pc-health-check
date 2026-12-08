// Parsers for the variable-length structures IOCTL_STORAGE_QUERY_PROPERTY returns. Pure
// and portable (layouts are fixed by winioctl.h for x64 and x86 alike), so the bounds
// checks on driver-supplied offsets are unit-tested on Linux.
#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "core/result.h"

namespace pchc::storage {

// STORAGE_BUS_TYPE values (winioctl.h).
enum class BusType : std::uint32_t {
    Unknown = 0, Scsi, Atapi, Ata, Ieee1394, Ssa, Fibre, Usb, Raid, Iscsi, Sas, Sata, Sd, Mmc, Virtual,
    FileBackedVirtual, Spaces, Nvme, Scm, Ufs,
};
std::wstring busTypeName(std::uint32_t busType);  // "NVMe", "SATA", ... or "Unknown (0x..)".

// STORAGE_DEVICE_DESCRIPTOR: Version(0) Size(4) DeviceType(8) DeviceTypeModifier(9)
// RemovableMedia(10) CommandQueueing(11) VendorIdOffset(12) ProductIdOffset(16)
// ProductRevisionOffset(20) SerialNumberOffset(24) BusType(28) RawPropertiesLength(32).
struct DeviceDescriptor {
    static constexpr std::size_t kFixedSize = 36;
    std::uint8_t deviceType = 0;
    bool removableMedia = false;
    std::uint32_t busType = 0;
    // Absent when the driver supplied no string (offset 0 / 0xFFFFFFFF), the offset points
    // outside the buffer, or the string is blank.
    std::optional<std::wstring> vendorId, productId, productRevision, serialNumber;
};
Result<DeviceDescriptor> parseDeviceDescriptor(std::span<const std::uint8_t> bytes);

// STORAGE_PROTOCOL_DATA_DESCRIPTOR: Version(0) Size(4), then STORAGE_PROTOCOL_SPECIFIC_DATA
// at 8 whose ProtocolDataOffset (at 24) / ProtocolDataLength (at 28) locate the payload,
// relative to the start of STORAGE_PROTOCOL_SPECIFIC_DATA. Returns the payload, which must
// lie entirely inside `bytes`.
inline constexpr std::size_t kProtocolSpecificDataOffset = 8;
Result<std::span<const std::uint8_t>> protocolDataPayload(std::span<const std::uint8_t> bytes);

}  // namespace pchc::storage
