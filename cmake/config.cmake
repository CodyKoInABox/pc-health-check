# Sources of the configuration and bottlenecks collector (startup programs, displays, Game
# Mode / GPU scheduling / visual effects, NVMe PCIe links), kept apart from the main source
# lists so parallel work does not collide. Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE
    src/core/config/config_report.cpp
    src/core/config/display.cpp
    src/core/config/labels.cpp
    src/core/config/startup.cpp
    src/core/rules/config.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/config_report_tests.cpp
        tests/config_rules_tests.cpp
        tests/config_startup_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/config_state.cpp)
    target_link_libraries(pchc_platform PUBLIC setupapi cfgmgr32 shell32 ole32 oleaut32)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/config_collector.cpp)
endif()
