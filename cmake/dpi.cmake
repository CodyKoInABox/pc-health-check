# High-DPI polish: fitting the initial window into the work area (see docs/ARCHITECTURE.md).
target_sources(pchc_core PRIVATE src/core/window_fit.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE tests/window_fit_tests.cpp)
endif()
