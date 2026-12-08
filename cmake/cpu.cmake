# Sources of the CPU collector, kept apart from the main source lists so parallel work does
# not collide with them. Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE
    src/core/cpu/cpuid.cpp
    src/core/cpu/topology.cpp
    src/core/cpu/signals.cpp
    src/core/cpu/cpu_report.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/cpuid_tests.cpp
        tests/topology_tests.cpp
        tests/cpu_signals_tests.cpp
        tests/cpu_report_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/cpu.cpp)
    target_link_libraries(pchc_platform PUBLIC pdh powrprof)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/cpu_collector.cpp)
endif()
