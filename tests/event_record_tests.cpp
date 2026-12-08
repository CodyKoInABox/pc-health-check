#include "core/events/event_record.h"
#include "event_fixtures.h"
#include "test_support.h"

using namespace pchc;
using namespace pchc::events;

TEST_CASE("event time: ISO 8601 UTC with any fraction length") {
    CHECK(parseIsoUtc(L"1970-01-01T00:00:00Z") == std::int64_t{0});
    CHECK(parseIsoUtc(L"1970-01-01T00:00:01.5Z") == std::int64_t{1500});
    CHECK(parseIsoUtc(L"2026-12-01T10:22:05.1234567Z") == std::int64_t{1796120525123});
    CHECK(!parseIsoUtc(L"2026-12-01T10:22:05"));        // No zone: refuse, never assume.
    CHECK(!parseIsoUtc(L"2026-12-01T10:22:05+02:00"));
    CHECK(!parseIsoUtc(L"2026-13-01T10:22:05Z"));
    CHECK(!parseIsoUtc(L"2026-12-01T10:22:05.Z"));
    CHECK(!parseIsoUtc(L""));
}

TEST_CASE("event: Kernel-Power 41 with named data") {
    const auto r = parseEventXml(test::kernelPower41(L"2026-11-30T08:00:00.0000000Z", L"0"));
    CHECK(r.ok());
    CHECK(r->provider == L"Microsoft-Windows-Kernel-Power");
    CHECK(r->eventId == 41);
    CHECK(r->level == Level::Critical);
    CHECK(r->channel == L"System");
    CHECK(r->recordId == 12001);
    CHECK(r->timeUnixMs == *parseIsoUtc(L"2026-11-30T08:00:00Z"));
    CHECK(r->get(L"BugcheckCode") && *r->get(L"BugcheckCode") == L"0");
    CHECK(r->get(L"missing") == nullptr);
}

TEST_CASE("event: EventID with qualifiers and unnamed classic data") {
    const auto r = parseEventXml(test::classic(L"disk", 7, 2, L"2026-11-01T00:00:00Z"));
    CHECK(r.ok());
    CHECK(r->eventId == 7);
    CHECK(r->get(L"param1") && *r->get(L"param1") == L"\\Device\\Harddisk1\\DR1");
}

TEST_CASE("event: UserData leaves become data items") {
    const auto r = parseEventXml(LR"(<Event><System><Provider Name='P'/><EventID>5</EventID><TimeCreated SystemTime='2026-01-01T00:00:00Z'/></System><UserData><Info xmlns='x'><Volume>C:</Volume><Code>0x1</Code></Info></UserData></Event>)");
    CHECK(r.ok());
    CHECK(r->get(L"Volume") && *r->get(L"Volume") == L"C:");
    CHECK(r->level == Level::Unset);
}

TEST_CASE("event: records without provider, id or time are rejected") {
    CHECK(!parseEventXml(L"<Event><System><EventID>1</EventID><TimeCreated SystemTime='2026-01-01T00:00:00Z'/></System></Event>").ok());
    CHECK(!parseEventXml(L"<Event><System><Provider Name='P'/><TimeCreated SystemTime='2026-01-01T00:00:00Z'/></System></Event>").ok());
    CHECK(!parseEventXml(L"<Event><System><Provider Name='P'/><EventID>1</EventID></System></Event>").ok());
    CHECK(!parseEventXml(L"<Event><System><Provider Name='P'/><EventID>99999</EventID><TimeCreated SystemTime='2026-01-01T00:00:00Z'/></System></Event>").ok());
    CHECK(!parseEventXml(L"not xml").ok());
}
