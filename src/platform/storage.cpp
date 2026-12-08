#include "platform/storage.h"

#include <winioctl.h>

#include <cstddef>
#include <cstring>
#include <string>

#include "core/storage/descriptors.h"
#include "core/storage/nvme.h"
#include "platform/handle.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

using storage::DiskSnapshot;
using storage::VolumeSnapshot;
using Bytes = std::vector<std::uint8_t>;

constexpr const wchar_t* kNeedsAdmin =
    L"Requires administrator rights (Tools > Restart as Administrator)";

// NVMe constants (NVM Express Base Specification 2.0): Identify CNS 01h = controller,
// Get Log Page identifier 02h = SMART / Health Information.
constexpr DWORD kNvmeIdentifyCnsController = 0x01;
constexpr DWORD kNvmeLogPageHealth = 0x02;

std::wstring drivePath(std::uint32_t n) { return L"\\\\.\\PhysicalDrive" + std::to_wstring(n); }

// Zero desired access: enough for IOCTL_STORAGE_QUERY_PROPERTY and other FILE_ANY_ACCESS
// controls, works for standard users, and cannot read or write disk contents.
UniqueHandle openQueryOnly(const std::wstring& path) {
    return UniqueHandle(CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0,
                                    nullptr));
}

// Read-only handle, which storage drivers require for some protocol-specific queries.
// Opening a physical drive for reading needs administrator rights.
UniqueHandle openReadOnly(const std::wstring& path) {
    return UniqueHandle(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                    OPEN_EXISTING, 0, nullptr));
}

std::wstring refusedReason(DWORD error, bool elevated) {
    if ((error == ERROR_ACCESS_DENIED || error == ERROR_PRIVILEGE_NOT_HELD) && !elevated) return kNeedsAdmin;
    return win32ErrorMessage(error);
}

Result<Bytes> ioctl(HANDLE h, DWORD code, const void* in, DWORD inSize, DWORD outSize, bool elevated) {
    Bytes out(outSize);
    DWORD returned = 0;
    if (!DeviceIoControl(h, code, const_cast<void*>(in), inSize, out.data(), outSize, &returned, nullptr))
        return Result<Bytes>::fail(refusedReason(GetLastError(), elevated));
    out.resize(returned);
    return out;
}

// Standard property query, sized from the STORAGE_DESCRIPTOR_HEADER the driver reports.
Result<Bytes> queryProperty(HANDLE h, STORAGE_PROPERTY_ID id, bool elevated) {
    STORAGE_PROPERTY_QUERY q{};
    q.PropertyId = id;
    q.QueryType = PropertyStandardQuery;
    auto header = ioctl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, static_cast<DWORD>(sizeof(q)),
                        static_cast<DWORD>(sizeof(STORAGE_DESCRIPTOR_HEADER)), elevated);
    if (!header) return header;
    if (header->size() < sizeof(STORAGE_DESCRIPTOR_HEADER)) return Result<Bytes>::fail(L"The driver returned no data");
    STORAGE_DESCRIPTOR_HEADER hdr{};
    std::memcpy(&hdr, header->data(), sizeof(hdr));
    if (hdr.Size < sizeof(STORAGE_DESCRIPTOR_HEADER) || hdr.Size > 64 * 1024)
        return Result<Bytes>::fail(L"The driver reported an invalid descriptor size");
    return ioctl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, static_cast<DWORD>(sizeof(q)), hdr.Size, elevated);
}

Result<bool> booleanAt8(Result<Bytes> r) {
    if (!r) return Failure{r.error()};
    if (r->size() < 9) return Result<bool>::fail(L"The driver returned a short descriptor");
    return (*r)[8] != 0;  // DEVICE_SEEK_PENALTY_DESCRIPTOR.IncursSeekPenalty / DEVICE_TRIM_DESCRIPTOR.TrimEnabled
}

// NVMe pass-through *query* (Identify or Get Log Page) via IOCTL_STORAGE_QUERY_PROPERTY with
// a STORAGE_PROTOCOL_SPECIFIC_DATA request, as documented by Microsoft for stornvme.
Result<Bytes> nvmeQuery(HANDLE h, STORAGE_PROPERTY_ID property, DWORD dataType, DWORD requestValue, DWORD length,
                        bool elevated) {
    const DWORD header = static_cast<DWORD>(offsetof(STORAGE_PROPERTY_QUERY, AdditionalParameters));
    const DWORD size = header + static_cast<DWORD>(sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA)) + length;
    Bytes buffer(size, 0);
    auto* query = reinterpret_cast<STORAGE_PROPERTY_QUERY*>(buffer.data());
    query->PropertyId = property;
    query->QueryType = PropertyStandardQuery;
    auto* data = reinterpret_cast<STORAGE_PROTOCOL_SPECIFIC_DATA*>(buffer.data() + header);
    data->ProtocolType = ProtocolTypeNvme;
    data->DataType = dataType;
    data->ProtocolDataRequestValue = requestValue;
    data->ProtocolDataRequestSubValue = 0;  // Identify: CNS-specific id 0; Log page: offset 0.
    data->ProtocolDataOffset = sizeof(STORAGE_PROTOCOL_SPECIFIC_DATA);
    data->ProtocolDataLength = length;
    auto r = ioctl(h, IOCTL_STORAGE_QUERY_PROPERTY, buffer.data(), size, size, elevated);
    if (!r) return r;
    auto payload = storage::protocolDataPayload(*r);
    if (!payload) return Failure{payload.error()};
    return Bytes(payload->begin(), payload->end());
}

// Tries the device-level query first, then the adapter-level one (drivers differ), first on
// the query-only handle and then, if refused, on a read-only handle.
Result<Bytes> nvmeQueryAny(HANDLE queryHandle, const std::wstring& path, DWORD dataType, DWORD requestValue,
                           DWORD length, bool elevated) {
    Result<Bytes> last = Failure{L"Not queried"};
    for (const STORAGE_PROPERTY_ID p : {StorageDeviceProtocolSpecificProperty, StorageAdapterProtocolSpecificProperty}) {
        last = nvmeQuery(queryHandle, p, dataType, requestValue, length, elevated);
        if (last) return last;
    }
    UniqueHandle readHandle = openReadOnly(path);
    if (!readHandle) {
        const DWORD error = GetLastError();
        // The query-only attempt already told us why; prefer "needs admin" when that is the cause.
        if (error == ERROR_ACCESS_DENIED && !elevated) return Result<Bytes>::fail(kNeedsAdmin);
        return last;
    }
    for (const STORAGE_PROPERTY_ID p : {StorageDeviceProtocolSpecificProperty, StorageAdapterProtocolSpecificProperty}) {
        last = nvmeQuery(readHandle.get(), p, dataType, requestValue, length, elevated);
        if (last) return last;
    }
    return last;
}

}  // namespace

std::vector<std::uint32_t> listPhysicalDisks() {
    std::vector<std::uint32_t> out;
    for (std::uint32_t n = 0; n < 64; ++n)
        if (openQueryOnly(drivePath(n))) out.push_back(n);
    return out;
}

DiskSnapshot readDisk(std::uint32_t number, bool elevated) {
    DiskSnapshot d;
    d.number = number;
    const std::wstring path = drivePath(number);
    UniqueHandle h = openQueryOnly(path);
    if (!h) {
        const std::wstring reason = refusedReason(GetLastError(), elevated);
        d.descriptor = Result<storage::DeviceDescriptor>::fail(reason);
        d.seekPenalty = d.trimSupported = Result<bool>::fail(reason);
        d.sizeBytes = Result<std::uint64_t>::fail(reason);
        return d;
    }

    if (auto raw = queryProperty(h.get(), StorageDeviceProperty, elevated))
        d.descriptor = storage::parseDeviceDescriptor(*raw);
    else
        d.descriptor = Result<storage::DeviceDescriptor>::fail(raw.error());

    d.seekPenalty = booleanAt8(queryProperty(h.get(), StorageDeviceSeekPenaltyProperty, elevated));
    d.trimSupported = booleanAt8(queryProperty(h.get(), StorageDeviceTrimProperty, elevated));

    if (auto geo = ioctl(h.get(), IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, nullptr, 0,
                         static_cast<DWORD>(sizeof(DISK_GEOMETRY_EX) + 256), elevated)) {
        if (geo->size() >= offsetof(DISK_GEOMETRY_EX, DiskSize) + sizeof(LARGE_INTEGER)) {
            LARGE_INTEGER size{};
            std::memcpy(&size, geo->data() + offsetof(DISK_GEOMETRY_EX, DiskSize), sizeof(size));
            d.sizeBytes = static_cast<std::uint64_t>(size.QuadPart);
        } else {
            d.sizeBytes = Result<std::uint64_t>::fail(L"The driver returned a short geometry structure");
        }
    } else {
        d.sizeBytes = Result<std::uint64_t>::fail(geo.error());
    }

    const bool nvme = d.descriptor && d.descriptor->busType == static_cast<std::uint32_t>(storage::BusType::Nvme);
    if (nvme) {
        auto id = nvmeQueryAny(h.get(), path, NVMeDataTypeIdentify, kNvmeIdentifyCnsController,
                               static_cast<DWORD>(storage::NvmeIdentifyController::kSize), elevated);
        d.nvmeIdentify = id ? storage::parseNvmeIdentifyController(*id)
                            : Result<storage::NvmeIdentifyController>::fail(id.error());
        auto log = nvmeQueryAny(h.get(), path, NVMeDataTypeLogPage, kNvmeLogPageHealth,
                                static_cast<DWORD>(storage::NvmeHealthLog::kSize), elevated);
        d.nvmeHealth = log ? storage::parseNvmeHealthLog(*log) : Result<storage::NvmeHealthLog>::fail(log.error());
    }
    return d;
}

std::vector<VolumeSnapshot> readVolumes() {
    std::vector<VolumeSnapshot> out;
    wchar_t name[MAX_PATH + 1];
    HANDLE find = FindFirstVolumeW(name, MAX_PATH + 1);
    if (find == INVALID_HANDLE_VALUE) return out;
    do {
        VolumeSnapshot v;
        v.volumeName = name;

        // Mount points (multi-string). Volumes without one (recovery, EFI) are not listed:
        // the user cannot act on them and their free space is by design small.
        std::vector<wchar_t> paths(512);
        DWORD needed = 0;
        if (!GetVolumePathNamesForVolumeNameW(name, paths.data(), static_cast<DWORD>(paths.size()), &needed) &&
            GetLastError() == ERROR_MORE_DATA) {
            paths.resize(needed);
            if (!GetVolumePathNamesForVolumeNameW(name, paths.data(), static_cast<DWORD>(paths.size()), &needed))
                continue;
        }
        for (const wchar_t* p = paths.data(); *p; p += wcslen(p) + 1) v.mountPoints.emplace_back(p);
        if (v.mountPoints.empty()) continue;
        if (GetDriveTypeW(v.mountPoints.front().c_str()) != DRIVE_FIXED) continue;

        wchar_t label[MAX_PATH + 1] = {};
        wchar_t fs[MAX_PATH + 1] = {};
        if (GetVolumeInformationW(name, label, MAX_PATH + 1, nullptr, nullptr, nullptr, fs, MAX_PATH + 1)) {
            v.label = label;
            v.fileSystem = std::wstring(fs);
        } else {
            v.fileSystem = Result<std::wstring>::fail(win32ErrorMessage(GetLastError()));
        }

        ULARGE_INTEGER callerFree{}, total{}, totalFree{};
        if (GetDiskFreeSpaceExW(v.mountPoints.front().c_str(), &callerFree, &total, &totalFree)) {
            v.totalBytes = static_cast<std::uint64_t>(total.QuadPart);
            v.freeBytes = static_cast<std::uint64_t>(totalFree.QuadPart);
        } else {
            const std::wstring reason = win32ErrorMessage(GetLastError());
            v.totalBytes = Result<std::uint64_t>::fail(reason);
            v.freeBytes = Result<std::uint64_t>::fail(reason);
        }

        // Which physical disks hold the volume. CreateFile needs the name without the
        // trailing backslash; zero access suffices for this FILE_ANY_ACCESS control.
        std::wstring device = v.volumeName;
        if (!device.empty() && device.back() == L'\\') device.pop_back();
        UniqueHandle vh = openQueryOnly(device);
        if (!vh) {
            v.diskNumbers = Result<std::vector<std::uint32_t>>::fail(win32ErrorMessage(GetLastError()));
        } else {
            Bytes buf(sizeof(VOLUME_DISK_EXTENTS) + 31 * sizeof(DISK_EXTENT));
            DWORD returned = 0;
            if (DeviceIoControl(vh.get(), IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buf.data(),
                                static_cast<DWORD>(buf.size()), &returned, nullptr) &&
                returned >= offsetof(VOLUME_DISK_EXTENTS, Extents)) {
                const auto* ext = reinterpret_cast<const VOLUME_DISK_EXTENTS*>(buf.data());
                std::vector<std::uint32_t> disks;
                const DWORD count = ext->NumberOfDiskExtents;
                for (DWORD i = 0; i < count && i < 32; ++i) {
                    const DWORD n = ext->Extents[i].DiskNumber;
                    bool seen = false;
                    for (std::uint32_t x : disks) seen = seen || x == n;
                    if (!seen) disks.push_back(n);
                }
                v.diskNumbers = std::move(disks);
            } else {
                v.diskNumbers = Result<std::vector<std::uint32_t>>::fail(win32ErrorMessage(GetLastError()));
            }
        }
        out.push_back(std::move(v));
    } while (FindNextVolumeW(find, name, MAX_PATH + 1));
    FindVolumeClose(find);
    return out;
}

}  // namespace pchc::platform
