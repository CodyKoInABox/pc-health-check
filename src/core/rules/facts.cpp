#include "core/rules/facts.h"

namespace pchc::rules {
namespace {

template <class T, class Extract>
Fact<T> read(const Property* p, Extract extract) {
    Fact<T> out;
    if (!p) return out;
    out.property = p;
    if (const auto* u = std::get_if<Unavailable>(&p->value)) {
        out.state = FactState::Unavailable;
        out.reason = u->reason;
        return out;
    }
    if (std::optional<T> v = extract(p->value)) {
        out.state = FactState::Present;
        out.value = std::move(*v);
        return out;
    }
    // Present but of the wrong type: a collector bug. Treat as not provided rather than guess.
    out.property = nullptr;
    return out;
}

}  // namespace

const Property* Facts::find(std::wstring_view key) const {
    for (const Property& p : component_.properties)
        if (p.key == key) return &p;
    return nullptr;
}

Fact<double> Facts::number(std::wstring_view key) const {
    return read<double>(find(key), [](const Value& v) -> std::optional<double> {
        if (const auto* i = std::get_if<std::int64_t>(&v)) return static_cast<double>(*i);
        if (const auto* d = std::get_if<double>(&v)) return *d;
        return std::nullopt;
    });
}

Fact<bool> Facts::flag(std::wstring_view key) const {
    return read<bool>(find(key), [](const Value& v) -> std::optional<bool> {
        if (const auto* b = std::get_if<bool>(&v)) return *b;
        return std::nullopt;
    });
}

Fact<std::wstring> Facts::text(std::wstring_view key) const {
    return read<std::wstring>(find(key), [](const Value& v) -> std::optional<std::wstring> {
        if (const auto* s = std::get_if<std::wstring>(&v)) return *s;
        return std::nullopt;
    });
}

Evidence evidenceOf(const Property& property) {
    std::wstring detail = property.key + L" = " + formatValue(property.value);
    if (isAvailable(property.value) && !property.unit.empty()) detail += L" " + property.unit;
    return {property.source, std::move(detail)};
}

}  // namespace pchc::rules
