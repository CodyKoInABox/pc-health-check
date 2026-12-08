# Sources of the devices and drivers collector, kept apart from the main source lists so
# parallel work on other collectors does not collide with them.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/devices/problem_codes.cpp
    src/core/devices/device_info.cpp src/core/devices/devices_view.cpp
    src/core/rules/devices.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/device_problem_codes_tests.cpp
        tests/device_info_tests.cpp
        tests/device_rules_tests.cpp
        tests/devices_view_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/devices.cpp)
    target_link_libraries(pchc_platform PUBLIC setupapi cfgmgr32)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/devices_collector.cpp
        src/ui/devices_list.cpp)
endif()

if(TARGET pchc_platform_probe)
    target_sources(pchc_platform_probe PRIVATE src/collectors/devices_collector.cpp)
endif()
