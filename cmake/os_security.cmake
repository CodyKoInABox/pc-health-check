# Sources of the OS integrity and security collector (pending restart, servicing logs,
# Windows Update, antivirus, firewall, UAC, core isolation, SMBv1, BitLocker, activation,
# restore points), kept apart from the main source lists so parallel work does not collide.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/os/cbs_log.cpp
    src/core/os/decode.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/cbs_log_tests.cpp
        tests/os_decode_tests.cpp)
endif()
