// Helpers for writing rule tests with synthetic evidence.
#pragma once

#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "core/model.h"

namespace pchc::test {

struct Kv {
    const wchar_t* key;
    Value value;
};

inline Property prop(const Kv& f) {
    return {f.key, f.value, L"", L"synthetic test data"};
}

inline Component component(Category category, const wchar_t* name, std::initializer_list<Kv> facts) {
    Component c;
    c.id = L"test/" + std::wstring(name);
    c.category = category;
    c.name = name;
    for (const Kv& f : facts) c.properties.push_back(prop(f));
    return c;
}

inline Report reportOf(std::vector<Component> components) {
    Report r;
    r.components = std::move(components);
    return r;
}

inline Value i(std::int64_t v) { return Value{v}; }
inline Value d(double v) { return Value{v}; }
inline Value b(bool v) { return Value{v}; }
inline Value t(const wchar_t* v) { return Value{std::wstring(v)}; }
inline Value na(const wchar_t* reason) { return Value{Unavailable{reason}}; }

// First finding with this rule id, or nullptr.
inline const Finding* find(const std::vector<Finding>& findings, const wchar_t* ruleId) {
    for (const Finding& f : findings)
        if (f.ruleId == ruleId) return &f;
    return nullptr;
}

inline std::size_t countOf(const std::vector<Finding>& findings, const wchar_t* ruleId) {
    std::size_t n = 0;
    for (const Finding& f : findings) n += f.ruleId == ruleId;
    return n;
}

}  // namespace pchc::test
