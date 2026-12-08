# Sources of the services collector (stopped automatic services, Service Control Manager crash
# events, disabled core services, missing executables), kept apart from the main source lists so
# parallel work does not collide. Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE
    src/core/services/service_events.cpp
    src/core/services/service_info.cpp
    src/core/services/services_report.cpp
    src/core/rules/services.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/services_events_tests.cpp
        tests/services_info_tests.cpp
        tests/services_report_tests.cpp
        tests/services_rules_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/services.cpp)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/services_collector.cpp)
endif()

if(TARGET pchc_platform_probe)
    target_sources(pchc_platform_probe PRIVATE src/collectors/services_collector.cpp)
endif()
