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
