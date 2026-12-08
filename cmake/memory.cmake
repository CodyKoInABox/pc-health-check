# Sources of the memory collector, kept apart from the main source lists so parallel work does
# not collide with them. Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE
    src/core/memory/channels.cpp
    src/core/memory/pagefile.cpp
    src/core/memory/part_number.cpp
    src/core/memory/diagnostics.cpp
    src/core/memory/memory_report.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/memory_channels_tests.cpp
        tests/memory_pagefile_tests.cpp
        tests/memory_part_number_tests.cpp
        tests/memory_diagnostics_tests.cpp
        tests/memory_report_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/memory.cpp)
    target_link_libraries(pchc_platform PUBLIC psapi)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/memory_collector.cpp)
endif()
