# The Overview page model (specs, health per part, uptime and lifetime), shared by the window and
# the exports. Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE src/core/dashboard/dashboard.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE tests/dashboard_tests.cpp tests/overview_export_tests.cpp)
endif()
