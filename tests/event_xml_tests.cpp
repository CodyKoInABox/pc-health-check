#include "core/events/xml.h"
#include "test_support.h"

using namespace pchc;

TEST_CASE("xml: elements, attributes, text and namespaces") {
    const auto r = xml::parse(LR"(<?xml version="1.0"?>
<Event xmlns='http://schemas.microsoft.com/win/2004/08/events/event'>
  <System><Provider Name='Microsoft-Windows-Kernel-Power' Guid='{331c}'/><EventID>41</EventID></System>
  <e:Extra xmlns:e="x">v</e:Extra>
</Event>)");
    CHECK(r.ok());
    const xml::Element& root = *r;
    CHECK(root.name == L"Event");
    const xml::Element* system = root.child(L"System");
    CHECK(system != nullptr);
    CHECK(*system->child(L"Provider")->attribute(L"Name") == L"Microsoft-Windows-Kernel-Power");
    CHECK(system->child(L"EventID")->text == L"41");
    CHECK(root.child(L"Extra") && root.child(L"Extra")->text == L"v");
    CHECK(root.attribute(L"xmlns") != nullptr);
}

TEST_CASE("xml: entities, character references, CDATA and comments") {
    const auto r = xml::parse(L"<a t='&quot;x&apos;'>1 &lt; 2 &amp;&amp; &#65;&#x42;<!-- c --><![CDATA[<raw>]]>&gt;</a>");
    CHECK(r.ok());
    CHECK(r->text == L"1 < 2 && AB<raw>>");
    CHECK(*r->attribute(L"t") == L"\"x'");
}

TEST_CASE("xml: characters outside the BMP become a surrogate pair or one code unit") {
    const auto r = xml::parse(L"<a>&#x1F600;</a>");
    CHECK(r.ok());
    CHECK(r->text.size() == (sizeof(wchar_t) == 2 ? 2u : 1u));
}

TEST_CASE("xml: malformed input fails with a reason instead of guessing") {
    for (const wchar_t* bad : {L"", L"text", L"<a>", L"<a></b>", L"<a x=1/>", L"<a>&bogus;</a>", L"<a>&#xZZ;</a>",
                               L"<a/><b/>", L"<a x='<'/>", L"<a><![CDATA[x</a>"}) {
        const auto r = xml::parse(bad);
        CHECK(!r.ok());
        CHECK(r.error().find(L"Malformed event XML") == 0);
    }
}

TEST_CASE("xml: deep nesting is refused") {
    std::wstring deep;
    for (int i = 0; i < 100; ++i) deep += L"<a>";
    for (int i = 0; i < 100; ++i) deep += L"</a>";
    CHECK(!xml::parse(deep).ok());
}
