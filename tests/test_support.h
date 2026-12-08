// Minimal dependency-free test harness (keeps the toolchain requirements at "a C++20 compiler").
#pragma once

#include <cstdio>
#include <functional>
#include <vector>

namespace pchc::test {

struct Case {
    const char* name;
    std::function<void()> fn;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}
inline int& failures() {
    static int n = 0;
    return n;
}

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

inline int runAll() {
    for (const Case& c : registry()) {
        const int before = failures();
        c.fn();
        std::printf("[%s] %s\n", failures() == before ? " ok " : "FAIL", c.name);
    }
    std::printf("%zu cases, %d failed checks\n", registry().size(), failures());
    return failures() == 0 ? 0 : 1;
}

}  // namespace pchc::test

#define PCHC_CAT2(a, b) a##b
#define PCHC_CAT(a, b) PCHC_CAT2(a, b)
#define TEST_CASE(name)                                                                       \
    static void PCHC_CAT(test_fn_, __LINE__)();                                               \
    static ::pchc::test::Registrar PCHC_CAT(test_reg_, __LINE__)(name, PCHC_CAT(test_fn_, __LINE__)); \
    static void PCHC_CAT(test_fn_, __LINE__)()
#define CHECK(expr)                                                                \
    do {                                                                           \
        if (!(expr)) {                                                             \
            ++::pchc::test::failures();                                            \
            std::printf("  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #expr); \
        }                                                                          \
    } while (0)
