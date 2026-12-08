# Sources of the uptime and lifetime collector (power-on history from the System log, device
# install dates, monitor EDID, GPU on-time estimate). Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE
    src/core/lifetime/power_history.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/power_history_tests.cpp)
endif()
