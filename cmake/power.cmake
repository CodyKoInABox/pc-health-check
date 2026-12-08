# Sources of the battery and power collector, kept apart from the main source lists so
# parallel work on other collectors does not collide with them.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/power/battery_data.cpp
    src/core/power/battery_info.cpp
    src/core/power/labels.cpp
    src/core/rules/power.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/battery_data_tests.cpp
        tests/power_tests.cpp
        tests/power_labels_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/power.cpp)
    # SetupAPI lists the battery device interface; powrprof is already linked for the CPU collector.
    target_link_libraries(pchc_platform PUBLIC setupapi powrprof)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/power_collector.cpp)
endif()

if(TARGET pchc_platform_probe)
    target_sources(pchc_platform_probe PRIVATE src/collectors/power_collector.cpp)
endif()
