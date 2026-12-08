# Sources of the network adapter collector (error and discard counters, media state, DHCP and DNS
# configuration, Wi-Fi link, driver reset events), kept apart from the main source lists so
# parallel work does not collide. Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE
    src/core/network/adapter_info.cpp
    src/core/network/network_events.cpp
    src/core/network/network_report.cpp
    src/core/rules/network.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/network_events_tests.cpp
        tests/network_info_tests.cpp
        tests/network_report_tests.cpp
        tests/network_rules_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/network.cpp)
    target_link_libraries(pchc_platform PUBLIC iphlpapi)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/network_collector.cpp)
endif()

if(TARGET pchc_platform_probe)
    target_sources(pchc_platform_probe PRIVATE src/collectors/network_collector.cpp)
endif()
