# Opt-in active tests (CPU load, memory patterns, disk read speed), kept apart from the main
# source lists so parallel work does not collide with them. See docs/ACTIVE-TESTS.md.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/active/workload.cpp
    src/core/active/memory_patterns.cpp
    src/core/active/load_stats.cpp
    src/core/active/disk_class.cpp
    src/core/active/active_report.cpp
    src/core/rules/active.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/active_workload_tests.cpp
        tests/active_memory_tests.cpp
        tests/active_stats_tests.cpp
        tests/active_report_tests.cpp
        tests/active_rules_tests.cpp)
endif()

if(TARGET pchc_platform)
    # pdh (performance counters) is already linked for the CPU collector.
    target_sources(pchc_platform PRIVATE
        src/platform/active_cpu.cpp
        src/platform/active_memory.cpp
        src/platform/active_disk.cpp)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/ui/active_tests_window.cpp)
endif()
