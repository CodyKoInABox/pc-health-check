# Sources of the uptime and lifetime collector (power-on history from the System log, device
# install dates, monitor EDID, GPU on-time estimate). Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE
    src/core/lifetime/edid.cpp
    src/core/lifetime/lifetime_report.cpp
    src/core/lifetime/power_history.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/edid_tests.cpp
        tests/lifetime_report_tests.cpp
        tests/power_history_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/lifetime.cpp)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/lifetime_collector.cpp)
endif()

if(TARGET pchc_platform_probe)
    target_sources(pchc_platform_probe PRIVATE src/collectors/lifetime_collector.cpp)
endif()
