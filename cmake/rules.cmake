# Sources of the rules engine and the summary model, kept apart from the main source lists
# so that parallel work on the core library does not collide with them.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/rules/facts.cpp
    src/core/rules/rule.cpp
    src/core/rules/storage.cpp
    src/core/rules/hardware.cpp
    src/core/rules/stability.cpp
    src/core/rules/system.cpp
    src/core/rules/coverage.cpp
    src/core/rules/rules.cpp
    src/core/summary.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/facts_tests.cpp
        tests/storage_rules_tests.cpp
        tests/hardware_rules_tests.cpp
        tests/stability_rules_tests.cpp
        tests/system_rules_tests.cpp
        tests/rules_engine_tests.cpp
        tests/summary_tests.cpp
        tests/rules_doc_tests.cpp)
    target_compile_definitions(pchc_core_tests PRIVATE PCHC_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
endif()
