#include "core/summary.h"
#include "test_support.h"

using namespace pchc;

namespace {

Finding finding(Category cat, Status status, const wchar_t* subject, const wchar_t* title, const wchar_t* rec = L"",
                TagSet tags = {}) {
    Finding f;
    f.category = cat;
    f.status = status;
    f.subject = subject;
    f.title = title;
    f.recommendation = rec;
    f.tags = tags;
    return f;
}

std::vector<Finding> sample() {
    return {
        finding(Category::Storage, Status::Confirmed, L"Disk 0", L"Drive failing", L"Back up and replace.", {Tag::Wear}),
        finding(Category::Storage, Status::Possible, L"Disk 1", L"Reallocated sectors", L"Back up and replace.", {Tag::Wear}),
        finding(Category::Storage, Status::Ok, L"Disk 2", L"SSD wear is low", L"", {Tag::Wear}),
        finding(Category::Memory, Status::Possible, L"Memory", L"Below rated speed", L"Check XMP."),
        finding(Category::Memory, Status::Ok, L"Memory", L"No errors"),
        finding(Category::Security, Status::Unavailable, L"Security", L"BitLocker: could not be verified"),
        finding(Category::System, Status::Info, L"Firmware", L"UEFI mode", L"Look for updates."),
    };
}

}  // namespace

TEST_CASE("summary: sections are always the same seven, in display order") {
    const Summary s = buildSummary({});
    CHECK(s.sections.size() == kSectionCount);
    CHECK(s.sections[0].id == SectionId::Problems);
    CHECK(s.sections.back().id == SectionId::WorkingFine);
    for (const SummarySection& sec : s.sections) CHECK(sec.items.empty() && !sec.title.empty() && !sec.meaning.empty());
}

TEST_CASE("summary: findings land in the section of their status") {
    const auto f = sample();
    const Summary s = buildSummary(f);
    CHECK(s.section(SectionId::Problems).items.size() == 1);
    CHECK(s.section(SectionId::Problems).items[0].text == L"Disk 0: Drive failing");
    CHECK(s.section(SectionId::NeedsAttention).items.size() == 2);
    CHECK(s.section(SectionId::CouldNotVerify).items.size() == 1);
    CHECK(s.section(SectionId::WorkingFine).items.size() == 2);
}

TEST_CASE("summary: info findings are in no verdict section") {
    const auto f = sample();
    const Summary s = buildSummary(f);
    std::size_t total = 0;
    for (SectionId id : {SectionId::Problems, SectionId::NeedsAttention, SectionId::CouldNotVerify, SectionId::WorkingFine})
        total += s.section(id).items.size();
    CHECK(total == f.size() - 1);
}

TEST_CASE("summary: wear lists every wear-tagged finding, worst first, never unavailable ones") {
    auto f = sample();
    f.push_back(finding(Category::Storage, Status::Unavailable, L"Disk 3", L"wear unknown", L"", {Tag::Wear}));
    const Summary s = buildSummary(f);
    const auto& wear = s.section(SectionId::Wear).items;
    CHECK(wear.size() == 3);
    CHECK(wear[0].status == Status::Confirmed);
    CHECK(wear[1].status == Status::Possible);
    CHECK(wear[2].status == Status::Ok);
}

TEST_CASE("summary: bottlenecks list confirmed then possible slowdowns and settings, never security or info") {
    const std::vector<Finding> f = {
        finding(Category::Configuration, Status::Possible, L"Display 1", L"60 Hz of 144 Hz", L"", {Tag::Bottleneck, Tag::Misconfiguration}),
        finding(Category::Storage, Status::Confirmed, L"C:", L"Almost no free space", L"", {Tag::Maintenance, Tag::Bottleneck}),
        finding(Category::Security, Status::Possible, L"UAC", L"UAC is off", L"", {Tag::Security, Tag::Misconfiguration}),
        finding(Category::Configuration, Status::Info, L"Startup", L"12 programs", L"", {Tag::Bottleneck}),
        finding(Category::Configuration, Status::Ok, L"Power plan", L"Balanced", L"", {Tag::Bottleneck, Tag::Misconfiguration}),
        finding(Category::Configuration, Status::Possible, L"Startup", L"30 programs", L"", {Tag::Bottleneck}),
    };
    const Summary s = buildSummary(f);
    const auto& items = s.section(SectionId::Bottlenecks).items;
    CHECK(items.size() == 3);
    if (!(items.size() == 3)) return;
    CHECK(items[0].finding == 1);
    CHECK(items[1].finding == 0);
    CHECK(items[2].finding == 5);
    CHECK(!(isBottleneck(f[2])));
    CHECK(s.section(SectionId::Bottlenecks).title == L"Bottlenecks");
}

TEST_CASE("summary: recommended actions are deduplicated, merge subjects and put the worst first") {
    const auto f = sample();
    const Summary s = buildSummary(f);
    const auto& rec = s.section(SectionId::RecommendedActions).items;
    CHECK(rec.size() == 3);
    CHECK(rec[0].text == L"Back up and replace. (Disk 0, Disk 1)");
    CHECK(rec[0].status == Status::Confirmed);
    CHECK(rec[0].finding == 0);
    CHECK(rec[1].text == L"Check XMP. (Memory)");
    CHECK(rec[2].status == Status::Info);
}

TEST_CASE("summary: ok and unavailable findings never produce actions") {
    std::vector<Finding> f = {finding(Category::Memory, Status::Ok, L"M", L"fine", L"do nothing"),
                              finding(Category::Memory, Status::Unavailable, L"M", L"unknown", L"try admin")};
    CHECK(buildSummary(f).section(SectionId::RecommendedActions).items.empty());
}

TEST_CASE("summary: a category filter keeps indexes into the full list") {
    const auto f = sample();
    const Summary s = buildSummary(f, Category::Memory);
    CHECK(s.section(SectionId::Problems).items.empty());
    CHECK(s.section(SectionId::NeedsAttention).items.size() == 1);
    CHECK(s.section(SectionId::NeedsAttention).items[0].finding == 3);
    CHECK(s.section(SectionId::WorkingFine).items[0].finding == 4);
}

TEST_CASE("summary: category headline restates counts, with correct plurals") {
    CategorySummary c;
    CHECK(categoryHeadline(c) == L"Not checked");
    c.confirmed = 1;
    c.possible = 2;
    c.unavailable = 3;
    c.ok = 4;
    CHECK(categoryHeadline(c) == L"1 problem \u00B7 2 possible \u00B7 3 not verified \u00B7 4 OK");
    CategorySummary only;
    only.ok = 1;
    CHECK(categoryHeadline(only) == L"1 OK");
}

TEST_CASE("summary: the details text has the meaning, the action and the evidence") {
    Finding f = finding(Category::Storage, Status::Possible, L"Disk 1", L"Reallocated sectors", L"Back up.", {Tag::Wear});
    f.explanation = L"The drive moved data.";
    f.evidence.push_back({L"ATA SMART", L"ata.reallocated_sectors = 24"});
    const std::wstring d = describeFinding(f);
    CHECK(d.find(L"Reallocated sectors\r\n") == 0);
    CHECK(d.find(L"Disk 1 \u00B7 Storage \u00B7 Possible problem \u00B7 shows wear") != std::wstring::npos);
    CHECK(d.find(L"What it means\r\nThe drive moved data.") != std::wstring::npos);
    CHECK(d.find(L"What you can do\r\nBack up.") != std::wstring::npos);
    CHECK(d.find(L"  ATA SMART: ata.reallocated_sectors = 24") != std::wstring::npos);
}

TEST_CASE("summary: the details text leaves out empty parts instead of printing blanks") {
    const std::wstring d = describeFinding(finding(Category::System, Status::Ok, L"", L"All good"));
    CHECK(d.find(L"What it means") == std::wstring::npos);
    CHECK(d.find(L"What you can do") == std::wstring::npos);
    CHECK(d.find(L"Evidence") == std::wstring::npos);
}
