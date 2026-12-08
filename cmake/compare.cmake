# Report comparison: JSON reader, diff engine, comparison exporters and command-line parsing.
# Kept apart from the main source lists so parallel work does not collide with them.
# Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE
    src/core/compare/json_value.cpp
    src/core/compare/report_reader.cpp
    src/core/compare/metric_policy.cpp
    src/core/compare/diff.cpp
    src/core/compare/compare_export.cpp
    src/core/compare/cli_args.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/json_value_tests.cpp
        tests/report_reader_tests.cpp
        tests/diff_tests.cpp
        tests/compare_export_tests.cpp
        tests/cli_args_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE src/platform/file_read.cpp)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE
        src/ui/compare_files.cpp
        src/ui/compare_window.cpp)
endif()

# Developer tool: writes two synthetic reports for demonstrating comparison.
if(PCHC_BUILD_TOOLS)
    add_executable(pchc_compare_demo tools/compare_demo.cpp)
    target_link_libraries(pchc_compare_demo PRIVATE pchc_core)
endif()
