# Sources of the system overview collector, kept apart from the main source lists so that
# parallel work on the core library and on the app does not collide with them.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/format.cpp
    src/core/overview/os_identity.cpp
    src/core/overview/machine_identity.cpp
    src/core/overview/hardware_summary.cpp
    src/core/overview/system_overview.cpp
    src/core/overview/labels.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/format_tests.cpp
        tests/os_identity_tests.cpp
        tests/machine_identity_tests.cpp
        tests/hardware_summary_tests.cpp
        tests/system_overview_tests.cpp
        tests/labels_tests.cpp
        tests/system_overview_rules_tests.cpp)
endif()

if(TARGET pchc_platform)
    # files.cpp (computer name) moved here from the exe: the overview needs it in the library.
    target_sources(pchc_platform PRIVATE
        src/platform/files.cpp
        src/platform/sysinfo.cpp)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE
        src/collectors/system_overview_collector.cpp)
endif()
