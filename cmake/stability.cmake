# Sources of the stability collector (event log, crash dumps, Reliability Monitor), kept
# apart from the main source lists so parallel work on other collectors does not collide.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/events/xml.cpp
    src/core/events/event_record.cpp
    src/core/events/classify.cpp
    src/core/events/aggregate.cpp
    src/core/events/dump_header.cpp
    src/core/events/stability_report.cpp
    src/core/events/stability_view.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/event_xml_tests.cpp
        tests/event_record_tests.cpp
        tests/event_classify_tests.cpp
        tests/event_aggregate_tests.cpp
        tests/dump_header_tests.cpp
        tests/stability_report_tests.cpp
        tests/stability_view_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE
        src/platform/eventlog.cpp
        src/platform/crash_dumps.cpp)
    target_link_libraries(pchc_platform PUBLIC wevtapi)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE
        src/collectors/stability_collector.cpp
        src/ui/stability_list.cpp)
endif()
