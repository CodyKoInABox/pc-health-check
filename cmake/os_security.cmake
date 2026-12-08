# Sources of the OS integrity and security collector (pending restart, servicing logs,
# Windows Update, antivirus, firewall, UAC, core isolation, SMBv1, BitLocker, activation,
# restore points), kept apart from the main source lists so parallel work does not collide.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/os/cbs_log.cpp
    src/core/os/decode.cpp
    src/core/os/labels.cpp
    src/core/os/os_security_report.cpp
    src/core/rules/os_security.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/cbs_log_tests.cpp
        tests/os_decode_tests.cpp
        tests/os_security_report_tests.cpp
        tests/os_security_rules_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE
        src/platform/os_state.cpp
        src/platform/security_com.cpp)
    target_link_libraries(pchc_platform PUBLIC shell32)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/os_security_collector.cpp)
endif()
