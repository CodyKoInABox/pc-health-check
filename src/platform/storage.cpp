#include "platform/storage.h"

#include <winioctl.h>
// ntddscsi.h needs the types from windows.h / winioctl.h first.
#include <ntddscsi.h>

#include <array>
#include <cstddef>
#include <cstring>
#include <span>
#include <string>

#include "core/storage/ata.h"
#include "core/storage/descriptors.h"
#include "core/storage/nvme.h"
#include "core/text.h"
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

// What a protocol query must look like to be used; null accepts any payload.
using PayloadCheck = bool (*)(std::span<const std::uint8_t>);

// Tries both property levels (device and adapter; drivers differ) in the given order, first on
// the query-only handle and then, if refused, on a read-only handle. A payload the check refuses
// counts as a failed attempt, so the next level is tried.
Result<Bytes> nvmeQueryAny(HANDLE queryHandle, const std::wstring& path, DWORD dataType, DWORD requestValue,
                           DWORD length, bool elevated, bool adapterFirst = false, PayloadCheck check = nullptr,
                           const wchar_t* refused = nullptr) {
    const STORAGE_PROPERTY_ID device = StorageDeviceProtocolSpecificProperty;
    const STORAGE_PROPERTY_ID adapter = StorageAdapterProtocolSpecificProperty;
    const STORAGE_PROPERTY_ID order[2] = {adapterFirst ? adapter : device, adapterFirst ? device : adapter};
    Result<Bytes> last = Failure{L"Not queried"};
    auto attempt = [&](HANDLE h) {
        for (const STORAGE_PROPERTY_ID p : order) {
            last = nvmeQuery(h, p, dataType, requestValue, length, elevated);
            if (last && check && !check(*last)) last = Failure{refused ? refused : L"The driver returned unexpected data"};
            if (last) return true;
        }
        return false;
    };
    if (attempt(queryHandle)) return last;
    UniqueHandle readHandle = openReadOnly(path);
    if (!readHandle) {
        const DWORD error = GetLastError();
        // The query-only attempt already told us why; prefer "needs admin" when that is the cause.
        if (error == ERROR_ACCESS_DENIED && !elevated) return Result<Bytes>::fail(kNeedsAdmin);
        return last;
    }
    attempt(readHandle.get());
    return last;
}

// ---- ATA SMART ----------------------------------------------------------------------------
//
// Windows only accepts SMART_RCV_DRIVE_DATA, IOCTL_ATA_PASS_THROUGH and IOCTL_SCSI_PASS_THROUGH
// on a handle opened for reading *and writing* (the IOCTLs are defined with FILE_WRITE_ACCESS),
// so this is the one place a read/write handle is opened. What goes through it is limited by
// construction: every transport below takes an `AtaReadCommand` (IDENTIFY, SMART READ DATA,
// READ THRESHOLDS, RETURN STATUS) and gets its registers or CDB from core/storage/ata.h, which
// cannot express any other command. Nothing is ever written to the drive.

using storage::AtaReadCommand;

constexpr ULONG kAtaTimeoutSeconds = 5;
constexpr std::uint8_t kAtaStatusErr = 0x01;

struct AtaReply {
    Bytes sector;  // 512 bytes for data commands.
    std::uint8_t lbaMid = 0, lbaHigh = 0;
};

struct AtaTransport {
    const wchar_t* name;
    Result<AtaReply> (*run)(HANDLE, AtaReadCommand);
};

UniqueHandle openForAtaCommands(const std::wstring& path) {
    return UniqueHandle(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                    nullptr, OPEN_EXISTING, 0, nullptr));
}

Result<AtaReply> viaAtaPassThrough(HANDLE h, AtaReadCommand cmd) {
    struct Buffer {
        ATA_PASS_THROUGH_EX apt;
        ULONG filler;
        UCHAR data[storage::kAtaSectorSize];
    } b{};
    const bool dataIn = storage::ataCommandReturnsData(cmd);
    const storage::AtaTaskFile t = storage::ataTaskFile(cmd);
    b.apt.Length = sizeof(ATA_PASS_THROUGH_EX);
    b.apt.AtaFlags = ATA_FLAGS_DRDY_REQUIRED | (dataIn ? ATA_FLAGS_DATA_IN : 0);
    b.apt.DataTransferLength = dataIn ? static_cast<ULONG>(storage::kAtaSectorSize) : 0;
    b.apt.TimeOutValue = kAtaTimeoutSeconds;
    b.apt.DataBufferOffset = dataIn ? offsetof(Buffer, data) : 0;
    const UCHAR regs[8] = {t.features, t.sectorCount, t.lbaLow, t.lbaMid, t.lbaHigh, t.device, t.command, 0};
    std::memcpy(b.apt.CurrentTaskFile, regs, sizeof(regs));
    DWORD returned = 0;
    if (!DeviceIoControl(h, IOCTL_ATA_PASS_THROUGH, &b, static_cast<DWORD>(sizeof(b)), &b,
                         static_cast<DWORD>(sizeof(b)), &returned, nullptr))
        return Result<AtaReply>::fail(win32ErrorMessage(GetLastError()));
    if (b.apt.CurrentTaskFile[6] & kAtaStatusErr)
        return Result<AtaReply>::fail(L"The drive rejected the command (ATA error " +
                                      hex(b.apt.CurrentTaskFile[0], 2) + L")");
    AtaReply r;
    if (dataIn) r.sector.assign(b.data, b.data + sizeof(b.data));
    r.lbaMid = b.apt.CurrentTaskFile[3];
    r.lbaHigh = b.apt.CurrentTaskFile[4];
    return r;
}

Result<AtaReply> viaSmartIoctl(HANDLE h, AtaReadCommand cmd) {
    const bool dataIn = storage::ataCommandReturnsData(cmd);
    const storage::AtaTaskFile t = storage::ataTaskFile(cmd);
    SENDCMDINPARAMS in{};
    in.cBufferSize = dataIn ? static_cast<DWORD>(storage::kAtaSectorSize) : 0;
    in.irDriveRegs.bFeaturesReg = t.features;
    in.irDriveRegs.bSectorCountReg = t.sectorCount;
    in.irDriveRegs.bSectorNumberReg = t.lbaLow;
    in.irDriveRegs.bCylLowReg = t.lbaMid;
    in.irDriveRegs.bCylHighReg = t.lbaHigh;
    in.irDriveRegs.bDriveHeadReg = t.device;
    in.irDriveRegs.bCommandReg = t.command;
    const std::size_t payload = dataIn ? storage::kAtaSectorSize : sizeof(IDEREGS);
    Bytes out(offsetof(SENDCMDOUTPARAMS, bBuffer) + payload, 0);
    DWORD returned = 0;
    // RETURN STATUS has no data phase, so Windows routes it through the "send" control; it
    // still only reads the drive's status registers.
    const DWORD code = dataIn ? SMART_RCV_DRIVE_DATA : SMART_SEND_DRIVE_COMMAND;
    if (!DeviceIoControl(h, code, &in, static_cast<DWORD>(offsetof(SENDCMDINPARAMS, bBuffer)), out.data(),
                         static_cast<DWORD>(out.size()), &returned, nullptr))
        return Result<AtaReply>::fail(win32ErrorMessage(GetLastError()));
    const auto* o = reinterpret_cast<const SENDCMDOUTPARAMS*>(out.data());
    if (o->DriverStatus.bDriverError != 0)
        return Result<AtaReply>::fail(L"The drive rejected the command (driver error " +
                                      std::to_wstring(o->DriverStatus.bDriverError) + L", ATA error " +
                                      hex(o->DriverStatus.bIDEError, 2) + L")");
    AtaReply r;
    const std::uint8_t* p = out.data() + offsetof(SENDCMDOUTPARAMS, bBuffer);
    if (dataIn) {
        r.sector.assign(p, p + storage::kAtaSectorSize);
    } else {
        IDEREGS regs{};
        std::memcpy(&regs, p, sizeof(regs));
        r.lbaMid = regs.bCylLowReg;
        r.lbaHigh = regs.bCylHighReg;
    }
    return r;
}

template <std::size_t N>
Result<AtaReply> viaSat(HANDLE h, AtaReadCommand cmd, const std::array<std::uint8_t, N>& cdb) {
    static_assert(N <= 16);
    struct Buffer {
        SCSI_PASS_THROUGH spt;
        ULONG filler;
        UCHAR sense[32];
        UCHAR data[storage::kAtaSectorSize];
    } b{};
    const bool dataIn = storage::ataCommandReturnsData(cmd);
    b.spt.Length = sizeof(SCSI_PASS_THROUGH);
    b.spt.CdbLength = static_cast<UCHAR>(N);
    b.spt.SenseInfoLength = static_cast<UCHAR>(sizeof(b.sense));
    b.spt.DataIn = dataIn ? SCSI_IOCTL_DATA_IN : SCSI_IOCTL_DATA_UNSPECIFIED;
    b.spt.DataTransferLength = dataIn ? static_cast<ULONG>(storage::kAtaSectorSize) : 0;
    b.spt.TimeOutValue = kAtaTimeoutSeconds;
    b.spt.DataBufferOffset = offsetof(Buffer, data);
    b.spt.SenseInfoOffset = static_cast<ULONG>(offsetof(Buffer, sense));
    std::memcpy(b.spt.Cdb, cdb.data(), N);
    DWORD returned = 0;
    if (!DeviceIoControl(h, IOCTL_SCSI_PASS_THROUGH, &b, static_cast<DWORD>(sizeof(b)), &b,
                         static_cast<DWORD>(sizeof(b)), &returned, nullptr))
        return Result<AtaReply>::fail(win32ErrorMessage(GetLastError()));
    const std::span<const std::uint8_t> sense(b.sense, b.spt.SenseInfoLength);
    AtaReply r;
    if (dataIn) {
        if (b.spt.ScsiStatus != 0) {
            const auto key = storage::senseKey(sense);
            return Result<AtaReply>::fail(L"The device rejected the command (" +
                                          (key ? L"sense key " + std::to_wstring(*key)
                                               : L"SCSI status " + hex(b.spt.ScsiStatus, 2)) +
                                          L")");
        }
        if (b.spt.DataTransferLength < storage::kAtaSectorSize)
            return Result<AtaReply>::fail(L"The device returned " + std::to_wstring(b.spt.DataTransferLength) +
                                          L" of 512 bytes");
        r.sector.assign(b.data, b.data + sizeof(b.data));
        return r;
    }
    // CK_COND: the registers come back as sense data with CHECK CONDITION.
    const auto regs = storage::parseSatSense(sense);
    if (!regs) return Result<AtaReply>::fail(regs.error());
    if (regs->status & kAtaStatusErr)
        return Result<AtaReply>::fail(L"The drive rejected the command (ATA error " + hex(regs->error, 2) + L")");
    r.lbaMid = regs->lbaMid;
    r.lbaHigh = regs->lbaHigh;
    return r;
}

Result<AtaReply> viaSat16(HANDLE h, AtaReadCommand cmd) { return viaSat(h, cmd, storage::satCdb16(cmd)); }
Result<AtaReply> viaSat12(HANDLE h, AtaReadCommand cmd) { return viaSat(h, cmd, storage::satCdb12(cmd)); }

constexpr AtaTransport kSataTransports[] = {{L"IOCTL_ATA_PASS_THROUGH", viaAtaPassThrough},
                                            {L"SMART_RCV_DRIVE_DATA", viaSmartIoctl}};
constexpr AtaTransport kUsbTransports[] = {
    {L"SAT ATA PASS-THROUGH (16) via IOCTL_SCSI_PASS_THROUGH", viaSat16},
    {L"SAT ATA PASS-THROUGH (12) via IOCTL_SCSI_PASS_THROUGH", viaSat12}};

template <class T>
Result<T> sectorAs(const Result<AtaReply>& r, Result<T> (*parse)(std::span<const std::uint8_t>)) {
    if (!r) return Failure{r.error()};
    return parse(r->sector);
}

storage::AtaSnapshot readAta(const std::wstring& path, bool viaUsb, bool elevated) {
    storage::AtaSnapshot a;
    a.viaUsbBridge = viaUsb;
    const auto failAll = [&](const std::wstring& reason) {
        a.identify = Result<storage::AtaIdentify>::fail(reason);
        a.data = Result<storage::AtaSmartData>::fail(reason);
        a.thresholds = Result<std::vector<storage::AtaThreshold>>::fail(reason);
        a.passed = Result<bool>::fail(reason);
        return a;
    };
    UniqueHandle h = openForAtaCommands(path);
    if (!h) return failAll(refusedReason(GetLastError(), elevated));

    // Pick the first transport whose IDENTIFY comes back as valid IDENTIFY data: bridges that
    // ignore pass-through often "succeed" with zeros or junk, which the parser rejects.
    const std::span<const AtaTransport> transports =
        viaUsb ? std::span<const AtaTransport>(kUsbTransports) : std::span<const AtaTransport>(kSataTransports);
    const AtaTransport* chosen = nullptr;
    std::wstring why;
    for (const AtaTransport& t : transports) {
        a.identify = sectorAs(t.run(h.get(), AtaReadCommand::Identify), storage::parseAtaIdentify);
        if (a.identify) {
            chosen = &t;
            break;
        }
        why = a.identify.error();
    }
    if (!chosen) return failAll(viaUsb ? L"USB bridge doesn't pass SMART: " + why : why);
    a.transport = chosen->name;
    if (!a.identify->smartSupported || !a.identify->smartEnabled) return a;  // The facts layer explains.

    a.data = sectorAs(chosen->run(h.get(), AtaReadCommand::SmartReadData), storage::parseAtaSmartData);
    a.thresholds = sectorAs(chosen->run(h.get(), AtaReadCommand::SmartReadThresholds), storage::parseAtaSmartThresholds);
    if (const auto st = chosen->run(h.get(), AtaReadCommand::SmartReturnStatus))
        a.passed = storage::decodeSmartReturnStatus(st->lbaMid, st->lbaHigh);
    else
        a.passed = Result<bool>::fail(st.error());
    return a;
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
        // Adapter level first: Microsoft's stornvme sample asks for Identify Controller there, and a
        // device-level query was seen returning the namespace's Identify data instead.
        auto id = nvmeQueryAny(h.get(), path, NVMeDataTypeIdentify, kNvmeIdentifyCnsController,
                               static_cast<DWORD>(storage::NvmeIdentifyController::kSize), elevated, true,
                               storage::looksLikeIdentifyController,
                               L"The driver did not return the drive's Identify Controller data");
        d.nvmeIdentify = id ? storage::parseNvmeIdentifyController(*id)
                            : Result<storage::NvmeIdentifyController>::fail(id.error());
        auto log = nvmeQueryAny(h.get(), path, NVMeDataTypeLogPage, kNvmeLogPageHealth,
                                static_cast<DWORD>(storage::NvmeHealthLog::kSize), elevated);
        d.nvmeHealth = log ? storage::parseNvmeHealthLog(*log) : Result<storage::NvmeHealthLog>::fail(log.error());
    }
    if (d.descriptor) {
        const auto bus = static_cast<storage::BusType>(d.descriptor->busType);
        if (bus == storage::BusType::Ata || bus == storage::BusType::Sata) d.ata = readAta(path, false, elevated);
        else if (bus == storage::BusType::Usb) d.ata = readAta(path, true, elevated);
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
