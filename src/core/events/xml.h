// Minimal, non-validating XML reader for the event XML that EvtRender produces.
//
// Handles elements, attributes, character data, CDATA, comments, processing instructions and
// the predefined and numeric character entities. No DTDs, no external entities, no
// namespaces beyond dropping the prefix: that is all Windows event XML uses, and it keeps
// the parser small enough to test exhaustively. Malformed input fails with a reason.
#pragma once

#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/result.h"

namespace pchc::xml {

struct Element {
    std::wstring name;  // Local name (namespace prefix removed).
    std::vector<std::pair<std::wstring, std::wstring>> attributes;
    std::vector<Element> children;
    std::wstring text;  // All character data directly inside this element, entities decoded.

    const Element* child(std::wstring_view localName) const;  // First child with this name.
    const std::wstring* attribute(std::wstring_view localName) const;
};

// Parses one document and returns its root element.
Result<Element> parse(std::wstring_view document);

}  // namespace pchc::xml
