#include "core/events/event_record.h"

#include "core/cim.h"
#include "core/events/xml.h"
#include "core/text.h"

namespace pchc::events {
namespace {

std::optional<int> digits(std::wstring_view s, std::size_t at, std::size_t n) {
    if (at + n > s.size()) return std::nullopt;
    int v = 0;
    for (std::size_t i = 0; i < n; ++i) {
        const wchar_t c = s[at + i];
        if (c < L'0' || c > L'9') return std::nullopt;
        v = v * 10 + (c - L'0');
    }
    return v;
}

}  // namespace

const std::wstring* EventRecord::get(std::wstring_view name) const {
    for (const auto& [k, v] : data)
        if (k == name) return &v;
    return nullptr;
}

std::optional<std::int64_t> parseIsoUtc(std::wstring_view s) {
    // yyyy-mm-ddThh:mm:ss
    if (s.size() < 20 || s[4] != L'-' || s[7] != L'-' || s[10] != L'T' || s[13] != L':' || s[16] != L':')
        return std::nullopt;
    const auto year = digits(s, 0, 4), month = digits(s, 5, 2), day = digits(s, 8, 2);
    const auto hour = digits(s, 11, 2), minute = digits(s, 14, 2), second = digits(s, 17, 2);
    if (!year || !month || !day || !hour || !minute || !second) return std::nullopt;
    if (*year < 1601 || *month < 1 || *month > 12 || *day < 1 || *day > 31 || *hour > 23 || *minute > 59 ||
        *second > 60)
        return std::nullopt;
    std::size_t pos = 19;
    int millis = 0;
    if (s[pos] == L'.') {
        ++pos;
        int scale = 100;
        const std::size_t start = pos;
        while (pos < s.size() && s[pos] >= L'0' && s[pos] <= L'9') {
            millis += (s[pos] - L'0') * scale;
            scale /= 10;
            ++pos;
        }
        if (pos == start) return std::nullopt;
    }
    if (pos + 1 != s.size() || s[pos] != L'Z') return std::nullopt;
    const std::int64_t days = daysFromCivil(*year, *month, *day);
    return ((days * 24 + *hour) * 60 + *minute) * 60000 + std::int64_t{*second} * 1000 + millis;
}

Result<EventRecord> parseEventXml(std::wstring_view text) {
    auto doc = xml::parse(text);
    if (!doc) return Result<EventRecord>::fail(doc.error());
    const xml::Element& root = *doc;
    const xml::Element* system = root.child(L"System");
    if (!system) return Result<EventRecord>::fail(L"Event XML has no System element");

    EventRecord r;
    if (const xml::Element* p = system->child(L"Provider"))
        if (const std::wstring* name = p->attribute(L"Name")) r.provider = *name;
    if (r.provider.empty()) return Result<EventRecord>::fail(L"Event XML has no provider name");

    const xml::Element* id = system->child(L"EventID");
    const auto idValue = id ? parseUInt64(trim(id->text)) : std::nullopt;
    if (!idValue || *idValue > 0xFFFF) return Result<EventRecord>::fail(L"Event XML has no valid EventID");
    r.eventId = static_cast<std::uint32_t>(*idValue);

    if (const xml::Element* lv = system->child(L"Level"))
        if (const auto v = parseUInt64(trim(lv->text)); v && *v <= 5) r.level = static_cast<Level>(*v);

    const xml::Element* created = system->child(L"TimeCreated");
    const std::wstring* stamp = created ? created->attribute(L"SystemTime") : nullptr;
    const auto when = stamp ? parseIsoUtc(*stamp) : std::nullopt;
    if (!when) return Result<EventRecord>::fail(L"Event XML has no valid TimeCreated");
    r.timeUnixMs = *when;

    if (const xml::Element* ch = system->child(L"Channel")) r.channel = std::wstring(trim(ch->text));
    if (const xml::Element* rec = system->child(L"EventRecordID"))
        if (const auto v = parseUInt64(trim(rec->text))) r.recordId = *v;

    if (const xml::Element* ed = root.child(L"EventData")) {
        int unnamed = 0;
        for (const xml::Element& d : ed->children) {
            if (d.name != L"Data") continue;
            const std::wstring* n = d.attribute(L"Name");
            r.data.emplace_back(n ? *n : L"param" + std::to_wstring(++unnamed), d.text);
        }
    }
    if (const xml::Element* ud = root.child(L"UserData")) {
        for (const xml::Element& top : ud->children)
            for (const xml::Element& leaf : top.children)
                if (leaf.children.empty()) r.data.emplace_back(leaf.name, leaf.text);
    }
    return r;
}

}  // namespace pchc::events
