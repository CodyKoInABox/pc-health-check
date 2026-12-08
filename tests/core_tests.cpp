#include "core/model.h"
#include "test_support.h"

using namespace pchc;

TEST_CASE("severity: confirmed > possible > unavailable > ok/info") {
    CHECK(worse(Status::Ok, Status::Unavailable) == Status::Unavailable);
    CHECK(worse(Status::Possible, Status::Unavailable) == Status::Possible);
    CHECK(worse(Status::Confirmed, Status::Possible) == Status::Confirmed);
    CHECK(worse(Status::Info, Status::Ok) == Status::Info);  // Ties keep the first.
}

TEST_CASE("formatValue renders every alternative without locale effects") {
    CHECK(formatValue(Value{Unavailable{L"needs admin"}}) == L"Unavailable");
    CHECK(formatValue(Value{true}) == L"Yes");
    CHECK(formatValue(Value{std::int64_t{-42}}) == L"-42");
    CHECK(formatValue(Value{1.5}) == L"1.5");
    CHECK(formatValue(Value{std::wstring{L"Samsung"}}) == L"Samsung");
    CHECK(!isAvailable(Value{Unavailable{}}));
    CHECK(isAvailable(Value{0.0}));
}

TEST_CASE("summarize counts per category and keeps the worst status") {
    std::vector<Finding> findings(4);
    findings[0].category = Category::Storage;
    findings[0].status = Status::Ok;
    findings[1].category = Category::Storage;
    findings[1].status = Status::Possible;
    findings[2].category = Category::Storage;
    findings[2].status = Status::Unavailable;
    findings[3].category = Category::Battery;
    findings[3].status = Status::Confirmed;

    const auto s = summarize(findings);
    const auto& storage = s[static_cast<std::size_t>(Category::Storage)];
    CHECK(storage.category == Category::Storage);
    CHECK(storage.worst == Status::Possible);
    CHECK(storage.ok == 1 && storage.possible == 1 && storage.unavailable == 1 && storage.confirmed == 0);
    CHECK(s[static_cast<std::size_t>(Category::Battery)].worst == Status::Confirmed);
    CHECK(!s[static_cast<std::size_t>(Category::Memory)].checked());
}

TEST_CASE("tags combine independently") {
    TagSet t{Tag::Wear, Tag::Maintenance};
    CHECK(t.has(Tag::Wear) && t.has(Tag::Maintenance) && !t.has(Tag::Security));
    CHECK(TagSet{}.empty());
}

TEST_CASE("every category has a display name") {
    for (std::size_t i = 0; i < kCategoryCount; ++i) CHECK(toString(static_cast<Category>(i)) != L"?");
}

int main() { return pchc::test::runAll(); }
