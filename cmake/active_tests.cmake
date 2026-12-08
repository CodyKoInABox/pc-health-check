# Opt-in active tests (CPU load, memory patterns, disk read speed), kept apart from the main
# source lists so parallel work does not collide with them. See docs/ACTIVE-TESTS.md.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/active/workload.cpp
    src/core/active/memory_patterns.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/active_workload_tests.cpp
        tests/active_memory_tests.cpp)
endif()
