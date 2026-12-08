# Sources of the stability collector (event log, crash dumps, Reliability Monitor), kept
# apart from the main source lists so parallel work on other collectors does not collide.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/events/xml.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/event_xml_tests.cpp)
endif()
