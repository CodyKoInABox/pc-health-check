# Health summary and recommendations: everyday-language pages built from findings, shared by the
# window and the exports. Included last from the top-level CMakeLists.txt.
target_sources(pchc_core PRIVATE src/core/guide/plain_text.cpp src/core/guide/health_summary.cpp src/core/guide/sheet.cpp
                                 src/core/guide/recommendations.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE tests/guide_tests.cpp tests/recommendations_tests.cpp)
endif()
