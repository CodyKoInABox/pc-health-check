#include "platform/eventlog.h"

#include <winevt.h>

#include <map>
#include <utility>
#include <vector>

#include "platform/win_error.h"

namespace pchc::platform {
namespace {

class EvtHandle {
public:
    EvtHandle() = default;
    explicit EvtHandle(EVT_HANDLE h) : h_(h) {}
    ~EvtHandle() { reset(); }
    EvtHandle(const EvtHandle&) = delete;
    EvtHandle& operator=(const EvtHandle&) = delete;
    EvtHandle(EvtHandle&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    EvtHandle& operator=(EvtHandle&& o) noexcept {
        if (this != &o) {
            reset();
            h_ = std::exchange(o.h_, nullptr);
        }
        return *this;
    }
    EVT_HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }
    void reset() {
        if (h_) EvtClose(h_);
        h_ = nullptr;
    }

private:
    EVT_HANDLE h_ = nullptr;
};

// GetLastError() is only meaningful right after a call that reported an error through it. Some
// event log implementations (Wine's wevtapi is a stub) fail without setting one, which would
// leave whatever an earlier, unrelated call left behind (a stale ERROR_INSUFFICIENT_BUFFER from
// a firmware table read once showed up as the reason an event log query failed). So every
// call that is followed by GetLastError() clears it first.
void clearLastError() { SetLastError(ERROR_SUCCESS); }

std::wstring failureText(DWORD err) {
    return err != 0 ? win32ErrorMessage(err)
                    : std::wstring(L"the event log returned no result and no error code (is the Windows Event Log service running?)");
}

// EvtRender into a growing buffer; empty on failure.
std::wstring renderXml(EVT_HANDLE event, std::vector<wchar_t>& buf) {
    DWORD used = 0, props = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        const DWORD bytes = static_cast<DWORD>(buf.size() * sizeof(wchar_t));
        clearLastError();
        if (EvtRender(nullptr, event, EvtRenderEventXml, bytes, buf.data(), &used, &props))
            return std::wstring(buf.data(), used / sizeof(wchar_t) > 0 ? used / sizeof(wchar_t) - 1 : 0);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER) return {};
        buf.resize(used / sizeof(wchar_t) + 1);
    }
    return {};
}

// The event's own message (EvtFormatMessageEvent); empty when the publisher has no message
// table on this machine, which is common and not an error.
std::wstring formatMessage(EVT_HANDLE publisher, EVT_HANDLE event, std::vector<wchar_t>& buf) {
    DWORD used = 0;
    for (int attempt = 0; attempt < 2; ++attempt) {
        clearLastError();
        if (EvtFormatMessage(publisher, event, 0, 0, nullptr, EvtFormatMessageEvent, static_cast<DWORD>(buf.size()),
                             buf.data(), &used))
            return std::wstring(buf.data(), used > 0 ? used - 1 : 0);
        if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || used > 64 * 1024) return {};
        buf.resize(used + 1);
    }
    return {};
}

}  // namespace

Result<EventReadResult> readEvents(const wchar_t* channel, const std::wstring& xpath, const EventReadOptions& options) {
    clearLastError();
    EvtHandle query(EvtQuery(nullptr, channel, xpath.c_str(),
                             static_cast<DWORD>(EvtQueryChannelPath) |
                                 (options.oldestFirst ? 0u : static_cast<DWORD>(EvtQueryReverseDirection))));
    if (!query) {
        return Result<EventReadResult>::fail(L"EvtQuery on the " + std::wstring(channel) + L" log failed: " +
                                             failureText(GetLastError()));
    }

    EventReadResult out;
    std::map<std::wstring, EvtHandle> publishers;  // Provider name -> metadata (null if unavailable).
    std::vector<wchar_t> xmlBuf(8192), msgBuf(2048);
    EVT_HANDLE batch[64];
    for (;;) {
        if (options.cancel && options.cancel->load(std::memory_order_relaxed)) break;
        DWORD returned = 0;
        clearLastError();
        if (!EvtNext(query.get(), static_cast<DWORD>(std::size(batch)), batch, options.batchTimeoutMs, 0, &returned)) {
            const DWORD err = GetLastError();
            if (err == ERROR_NO_MORE_ITEMS) break;
            if (out.records.empty())
                return Result<EventReadResult>::fail(L"EvtNext on the " + std::wstring(channel) +
                                                     L" log failed: " + failureText(err));
            out.capped = true;  // Keep what arrived; the counts become a lower bound.
            break;
        }
        for (DWORD i = 0; i < returned; ++i) {
            EvtHandle event(batch[i]);
            if (out.records.size() >= options.maxRecords) {
                out.capped = true;
                continue;
            }
            auto record = events::parseEventXml(renderXml(event.get(), xmlBuf));
            if (!record) {
                ++out.unparsed;
                continue;
            }
            if (options.formatMessages) {
                auto it = publishers.find(record->provider);
                if (it == publishers.end())
                    it = publishers.emplace(record->provider,
                                            EvtHandle(EvtOpenPublisherMetadata(nullptr, record->provider.c_str(), nullptr, 0, 0)))
                             .first;
                if (it->second) record->message = formatMessage(it->second.get(), event.get(), msgBuf);
            }
            out.records.push_back(std::move(*record));
        }
        if (out.capped) break;
    }
    return out;
}

Result<std::int64_t> oldestEventUnixMs(const wchar_t* channel) {
    EventReadOptions options;
    options.maxRecords = 1;
    options.formatMessages = false;
    options.oldestFirst = true;
    auto read = readEvents(channel, L"*", options);
    if (!read) return Result<std::int64_t>::fail(read.error());
    if (read->records.empty()) return Result<std::int64_t>::fail(L"The " + std::wstring(channel) + L" log is empty");
    return read->records.front().timeUnixMs;
}

}  // namespace pchc::platform
