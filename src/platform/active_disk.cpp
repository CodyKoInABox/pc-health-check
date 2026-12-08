// Read-speed runner. Writes exactly one file: a temporary file in %TEMP%, created with
// FILE_FLAG_DELETE_ON_CLOSE so Windows removes it even if the program is killed. Everything
// else is read-only: the optional raw-volume read opens the volume with GENERIC_READ.
#include <windows.h>
#include <winioctl.h>

#include <algorithm>
#include <memory>
#include <vector>

#include "core/active/disk_class.h"
#include "core/format.h"
#include "core/storage/storage_facts.h"
#include "platform/active_common.h"
#include "platform/handle.h"
#include "platform/storage.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

using namespace active_detail;
using active::DiskTestResult;
using active::TestEnd;

constexpr DWORD kSeqBlock = 1024 * 1024;
constexpr int kSeqDepth = 4;
constexpr std::uint64_t kMinFileBytes = 64ull * 1024 * 1024;
constexpr std::uint64_t kMinFreeAfterBytes = 2ull * 1024 * 1024 * 1024;

struct AlignedBuffer {
    explicit AlignedBuffer(std::size_t bytes) : size(bytes), data(VirtualAlloc(nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) {}
    ~AlignedBuffer() {
        if (data) VirtualFree(data, 0, MEM_RELEASE);
    }
    AlignedBuffer(const AlignedBuffer&) = delete;
    AlignedBuffer& operator=(const AlignedBuffer&) = delete;
    std::size_t size;
    void* data;
};

struct Request {
    OVERLAPPED ov{};
    std::unique_ptr<AlignedBuffer> buffer;
    bool pending = false;
};

void setOffset(OVERLAPPED& ov, std::uint64_t offset) {
    ov.Offset = static_cast<DWORD>(offset);
    ov.OffsetHigh = static_cast<DWORD>(offset >> 32);
}

std::uint64_t splitmix(std::uint64_t& x) {
    std::uint64_t z = (x += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}

// One synchronous overlapped transfer (the handles are opened FILE_FLAG_OVERLAPPED).
Result<DWORD> transfer(HANDLE h, bool write, void* buf, DWORD bytes, std::uint64_t offset, HANDLE event) {
    OVERLAPPED ov{};
    ov.hEvent = event;
    setOffset(ov, offset);
    const BOOL ok = write ? WriteFile(h, buf, bytes, nullptr, &ov) : ReadFile(h, buf, bytes, nullptr, &ov);
    if (!ok && GetLastError() != ERROR_IO_PENDING) return Result<DWORD>::fail(win32ErrorMessage(GetLastError()));
    DWORD done = 0;
    if (!GetOverlappedResult(h, &ov, &done, TRUE)) return Result<DWORD>::fail(win32ErrorMessage(GetLastError()));
    return done;
}

enum class Stop { None, Cancel, Time, Error };

struct SeqRead {
    Result<double> mbps;
    Stop stop = Stop::None;
};

// Reads [0, bytes) in 1 MiB blocks with kSeqDepth requests in flight.
SeqRead sequentialRead(HANDLE h, std::uint64_t bytes, const TestHooks& hooks, const Stopwatch& total, double from, double to,
                       const wchar_t* what) {
    SeqRead out;
    std::vector<Request> reqs(kSeqDepth);
    std::vector<UniqueHandle> events;
    for (Request& q : reqs) {
        q.buffer = std::make_unique<AlignedBuffer>(kSeqBlock);
        events.emplace_back(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!q.buffer->data || !events.back().get()) {
            out.mbps = Result<double>::fail(L"could not allocate read buffers");
            out.stop = Stop::Error;
            return out;
        }
        q.ov.hEvent = events.back().get();
    }
    std::uint64_t next = 0, done = 0;
    std::wstring error;
    const Stopwatch clock;
    const auto issue = [&](Request& q) {
        if (next >= bytes) return;
        ResetEvent(q.ov.hEvent);
        setOffset(q.ov, next);
        const DWORD len = static_cast<DWORD>(std::min<std::uint64_t>(kSeqBlock, bytes - next));
        if (!ReadFile(h, q.buffer->data, len, nullptr, &q.ov) && GetLastError() != ERROR_IO_PENDING) {
            error = win32ErrorMessage(GetLastError());
            return;
        }
        q.pending = true;
        next += len;
    };
    for (Request& q : reqs) issue(q);
    for (std::size_t i = 0; error.empty(); i = (i + 1) % reqs.size()) {
        Request& q = reqs[i];
        if (!q.pending) {
            if (std::none_of(reqs.begin(), reqs.end(), [](const Request& x) { return x.pending; })) break;
            continue;
        }
        DWORD got = 0;
        q.pending = false;
        if (!GetOverlappedResult(h, &q.ov, &got, TRUE)) {
            error = win32ErrorMessage(GetLastError());
            break;
        }
        done += got;
        if (isCancelled(hooks)) out.stop = Stop::Cancel;
        else if (total.seconds() > active::kDiskMaxSeconds) out.stop = Stop::Time;
        if (out.stop != Stop::None) break;
        report(hooks, from + (to - from) * static_cast<double>(done) / static_cast<double>(bytes),
               std::wstring(what) + L": " + mb(done) + L" of " + mb(bytes));
        issue(q);
    }
    const double seconds = clock.seconds();
    // Never free a buffer the disk may still write into.
    CancelIoEx(h, nullptr);
    for (Request& q : reqs) {
        DWORD ignored = 0;
        if (q.pending) GetOverlappedResult(h, &q.ov, &ignored, TRUE);
    }
    if (!error.empty()) {
        out.stop = Stop::Error;
        out.mbps = Result<double>::fail(error);
    } else if (out.stop == Stop::Cancel) {
        out.mbps = Result<double>::fail(L"cancelled before the read finished");
    } else if (out.stop == Stop::Time) {
        out.mbps = Result<double>::fail(L"stopped at the time limit before the read finished");
    } else {
        out.mbps = active::throughputMBps(done, seconds);
    }
    return out;
}

// Volume that holds `folder`: "C:\" -> "\\.\C:"; a mounted folder -> "\\?\Volume{...}".
Result<std::wstring> volumeDevice(const std::wstring& folder) {
    wchar_t root[MAX_PATH + 1];
    if (!GetVolumePathNameW(folder.c_str(), root, MAX_PATH)) return Result<std::wstring>::fail(L"GetVolumePathName: " + win32ErrorMessage(GetLastError()));
    std::wstring r = root;
    if (r.size() == 3 && r[1] == L':') return L"\\\\.\\" + r.substr(0, 2);
    wchar_t guid[64];
    if (!GetVolumeNameForVolumeMountPointW(root, guid, 64)) return Result<std::wstring>::fail(L"GetVolumeNameForVolumeMountPoint: " + win32ErrorMessage(GetLastError()));
    std::wstring g = guid;
    if (!g.empty() && g.back() == L'\\') g.pop_back();
    return g;
}

Result<std::uint32_t> diskOfVolume(const std::wstring& device) {
    UniqueHandle v(CreateFileW(device.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
    if (!v) return Result<std::uint32_t>::fail(L"opening " + device + L": " + win32ErrorMessage(GetLastError()));
    alignas(8) unsigned char buf[sizeof(VOLUME_DISK_EXTENTS) + 8 * sizeof(DISK_EXTENT)];
    DWORD got = 0;
    if (!DeviceIoControl(v.get(), IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS, nullptr, 0, buf, sizeof buf, &got, nullptr))
        return Result<std::uint32_t>::fail(L"IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS: " + win32ErrorMessage(GetLastError()));
    const auto* e = reinterpret_cast<const VOLUME_DISK_EXTENTS*>(buf);
    if (e->NumberOfDiskExtents == 0) return Result<std::uint32_t>::fail(L"the volume reports no disk");
    if (e->NumberOfDiskExtents != 1) return Result<std::uint32_t>::fail(L"the volume spans " + std::to_wstring(e->NumberOfDiskExtents) + L" disks");
    return static_cast<std::uint32_t>(e->Extents[0].DiskNumber);
}

void identifyDisk(DiskTestResult& r, const std::wstring& device, bool elevated) {
    const auto disk = diskOfVolume(device);
    if (!disk) {
        r.diskName = r.busType = r.mediaType = Result<std::wstring>::fail(disk.error());
        return;
    }
    const Component c = storage::diskComponent(readDisk(*disk, elevated));
    r.diskName = c.name;
    const auto text = [&](const wchar_t* key) -> Result<std::wstring> {
        for (const Property& p : c.properties) {
            if (p.key != key) continue;
            if (const auto* s = std::get_if<std::wstring>(&p.value)) return *s;
            if (const auto* u = std::get_if<Unavailable>(&p.value)) return Result<std::wstring>::fail(u->reason);
        }
        return Result<std::wstring>::fail(L"not reported");
    };
    r.busType = text(storage::key::kDiskBusType);
    r.mediaType = text(storage::key::kDiskMediaType);
}

bool fileGone(const std::wstring& path) {
    return GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES && GetLastError() == ERROR_FILE_NOT_FOUND;
}

}  // namespace

std::wstring tempFolder() {
    wchar_t buf[MAX_PATH + 2];
    const DWORD n = GetTempPathW(MAX_PATH + 1, buf);
    return n && n <= MAX_PATH ? std::wstring(buf, n) : std::wstring();
}

DiskTestResult runDiskReadTest(const DiskTestOptions& options, const TestHooks& hooks) {
    DiskTestResult r;
    const Stopwatch clock;
    r.fileBytes = std::clamp(options.fileBytes, kMinFileBytes, active::kDiskMaxFileBytes);
    r.fileBytes -= r.fileBytes % kSeqBlock;
    r.folder = tempFolder();
    r.random = Result<active::LatencyStats>::fail(L"not run");
    const auto finish = [&](TestEnd end, std::wstring failure = {}) {
        r.end = end;
        r.failure = std::move(failure);
        r.elapsedSeconds = clock.seconds();
        if (!r.failure.empty()) say(hooks, L"Disk test: " + r.failure + L".");
        report(hooks, 1, L"Disk test finished.");
        return r;
    };
    if (r.folder.empty()) return finish(TestEnd::Failed, L"the temporary folder could not be determined");

    ULARGE_INTEGER freeToUser{}, total{};
    if (!GetDiskFreeSpaceExW(r.folder.c_str(), &freeToUser, &total, nullptr))
        return finish(TestEnd::Failed, L"free space could not be read (" + win32ErrorMessage(GetLastError()) + L")");
    const std::uint64_t need = r.fileBytes + std::max(kMinFreeAfterBytes, total.QuadPart / 10);
    if (freeToUser.QuadPart < need)
        return finish(TestEnd::Failed, L"not enough free space in " + r.folder + L": " + mb(freeToUser.QuadPart) + L" free, the test needs " +
                                           mb(need) + L" so the disk keeps at least 10 % (and 2 GB) free");

    const auto device = volumeDevice(r.folder);
    if (device) {
        r.rawVolume = *device;
        identifyDisk(r, *device, options.elevated);
    } else {
        r.diskName = r.busType = r.mediaType = Result<std::wstring>::fail(device.error());
    }
    say(hooks, L"Disk: " + (r.diskName ? *r.diskName : r.diskName.error()) + L"; class " +
                   std::wstring(active::diskClassName(r.busType && r.mediaType ? active::classifyDisk(*r.busType, *r.mediaType) : active::DiskClass::Unknown)) + L".");

    const std::wstring path = r.folder + L"PC-Health-Check-read-test-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    UniqueHandle file(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH |
                                      FILE_FLAG_OVERLAPPED,
                                  nullptr));
    if (!file) return finish(TestEnd::Failed, L"the temporary file could not be created (" + win32ErrorMessage(GetLastError()) + L")");
    say(hooks, L"Writing the temporary file " + path + L" (" + mb(r.fileBytes) + L", deleted automatically when the test ends).");

    UniqueHandle event(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    AlignedBuffer buffer(kSeqBlock);
    TestEnd end = TestEnd::Completed;
    std::wstring failure;
    if (!buffer.data || !event) {
        end = TestEnd::Failed;
        failure = L"could not allocate buffers";
    }
    // Incompressible data, so drives that compress or deduplicate cannot shortcut the reads.
    std::uint64_t state = static_cast<std::uint64_t>(GetTickCount64()) ^ GetCurrentProcessId();
    for (std::uint64_t at = 0; end == TestEnd::Completed && at < r.fileBytes; at += kSeqBlock) {
        auto* words = static_cast<std::uint64_t*>(buffer.data);
        for (std::size_t i = 0; i < kSeqBlock / 8; ++i) words[i] = splitmix(state);
        const auto wrote = transfer(file.get(), true, buffer.data, kSeqBlock, at, event.get());
        if (!wrote || *wrote != kSeqBlock) {
            end = TestEnd::Failed;
            failure = L"writing the temporary file failed (" + (wrote ? std::wstring(L"short write") : wrote.error()) + L")";
        } else if (isCancelled(hooks)) {
            end = TestEnd::Cancelled;
        } else if (clock.seconds() > active::kDiskMaxSeconds) {
            end = TestEnd::TimeLimit;
        }
        report(hooks, 0.4 * static_cast<double>(at + kSeqBlock) / static_cast<double>(r.fileBytes), L"Preparing: writing " + mb(at + kSeqBlock) + L" of " + mb(r.fileBytes));
    }
    if (end == TestEnd::Completed) FlushFileBuffers(file.get());

    if (end == TestEnd::Completed) {
        say(hooks, L"Reading it back sequentially (1 MiB blocks, 4 in flight, Windows cache bypassed).");
        const SeqRead seq = sequentialRead(file.get(), r.fileBytes, hooks, clock, 0.4, 0.7, L"Sequential read");
        r.seqMBps = seq.mbps;
        if (seq.stop == Stop::Cancel) end = TestEnd::Cancelled;
        else if (seq.stop == Stop::Time) end = TestEnd::TimeLimit;
        else if (seq.stop == Stop::Error) {
            end = TestEnd::Failed;
            failure = L"reading the temporary file failed (" + seq.mbps.error() + L")";
        }
        if (seq.mbps) say(hooks, L"Sequential read: " + formatDecimal(*seq.mbps, 1) + L" MB/s.");
    } else {
        r.seqMBps = Result<double>::fail(L"the temporary file was not completely written");
    }

    if (end == TestEnd::Completed) {
        say(hooks, L"Random 4 KiB reads for " + formatDecimal(active::kDiskRandomSeconds, 0) + L" s (1 in flight).");
        AlignedBuffer small(active::kDiskRandomBlockBytes);
        std::vector<double> latencies;
        const std::uint64_t blocks = r.fileBytes / active::kDiskRandomBlockBytes;
        const Stopwatch phase;
        std::wstring error;
        while (phase.seconds() < active::kDiskRandomSeconds && latencies.size() < 200000) {
            const std::uint64_t offset = (splitmix(state) % blocks) * active::kDiskRandomBlockBytes;
            const double t0 = phase.seconds();
            const auto got = transfer(file.get(), false, small.data, active::kDiskRandomBlockBytes, offset, event.get());
            if (!got) {
                error = got.error();
                break;
            }
            latencies.push_back((phase.seconds() - t0) * 1e6);
            if (latencies.size() % 64 == 0) {
                if (isCancelled(hooks)) {
                    end = TestEnd::Cancelled;
                    break;
                }
                report(hooks, 0.7 + 0.2 * phase.seconds() / active::kDiskRandomSeconds, L"Random reads: " + std::to_wstring(latencies.size()));
            }
        }
        const double seconds = phase.seconds();
        if (!error.empty()) r.random = Result<active::LatencyStats>::fail(error);
        else if (end == TestEnd::Cancelled) r.random = Result<active::LatencyStats>::fail(L"cancelled");
        else r.random = active::summarizeRandomReads(latencies, seconds, active::kDiskRandomBlockBytes);
        if (r.random)
            say(hooks, L"Random 4 KiB: " + formatDecimal(r.random->iops, 0) + L" reads/s, median " + formatDecimal(r.random->medianMs, 3) + L" ms.");
    }

    file.reset();  // Delete-on-close removes the file now.
    r.fileDeleted = fileGone(path);
    if (!r.fileDeleted && DeleteFileW(path.c_str())) r.fileDeleted = fileGone(path);
    say(hooks, r.fileDeleted ? L"Temporary file deleted." : L"WARNING: the temporary file could not be deleted: " + path);

    if (options.rawVolume && end == TestEnd::Completed) {
        if (r.rawVolume.empty()) {
            r.rawSeqMBps = Result<double>::fail(L"the volume could not be determined");
        } else {
            say(hooks, L"Reading the start of volume " + r.rawVolume + L" directly (read-only).");
            UniqueHandle volume(CreateFileW(r.rawVolume.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                            FILE_FLAG_NO_BUFFERING | FILE_FLAG_OVERLAPPED, nullptr));
            if (!volume) {
                const DWORD e = GetLastError();
                r.rawSeqMBps = Result<double>::fail(e == ERROR_ACCESS_DENIED && !options.elevated
                                                        ? std::wstring(L"reading a volume directly requires administrator rights")
                                                        : L"opening the volume: " + win32ErrorMessage(e));
            } else {
                GET_LENGTH_INFORMATION len{};
                DWORD got = 0;
                std::uint64_t bytes = r.fileBytes;
                if (DeviceIoControl(volume.get(), IOCTL_DISK_GET_LENGTH_INFO, nullptr, 0, &len, sizeof len, &got, nullptr))
                    bytes = std::min<std::uint64_t>(bytes, static_cast<std::uint64_t>(len.Length.QuadPart) / kSeqBlock * kSeqBlock);
                const SeqRead raw = sequentialRead(volume.get(), bytes, hooks, clock, 0.9, 1.0, L"Raw volume read");
                r.rawSeqMBps = raw.mbps;
                if (raw.stop == Stop::Cancel) end = TestEnd::Cancelled;
                else if (raw.stop == Stop::Time) end = TestEnd::TimeLimit;
                if (raw.mbps) say(hooks, L"Raw volume sequential read: " + formatDecimal(*raw.mbps, 1) + L" MB/s.");
            }
            if (!*r.rawSeqMBps) say(hooks, L"Raw volume read: " + r.rawSeqMBps->error() + L".");
        }
    }
    return finish(end, failure);
}

}  // namespace pchc::platform
