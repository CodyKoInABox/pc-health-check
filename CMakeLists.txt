cmake_minimum_required(VERSION 3.21)

project(pc_health_check
    VERSION 0.1.0
    DESCRIPTION "Portable, read-only Windows health check-up"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Fully static CRT on MSVC: the exe must run on a clean Windows without VC++ redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(PCHC_BUILD_TESTS "Build the portable core unit tests" OFF)

# ---------------------------------------------------------------------------
# Shared compiler settings
# ---------------------------------------------------------------------------
add_library(pchc_options INTERFACE)
if(MSVC)
    target_compile_options(pchc_options INTERFACE /W4 /permissive- /utf-8 /Zc:__cplusplus /EHsc)
else()
    target_compile_options(pchc_options INTERFACE -Wall -Wextra -Wpedantic -Wshadow -Wconversion
        -ffunction-sections -fdata-sections)
endif()

# ---------------------------------------------------------------------------
# Portable core: data model, analysis, exporters. No Windows headers allowed,
# so it compiles and unit-tests on any host (including the Linux dev box).
# ---------------------------------------------------------------------------
add_library(pchc_core STATIC
    src/core/model.cpp
    src/core/runner.cpp
    src/core/export/encoding.cpp
    src/core/export/timefmt.cpp
    src/core/export/report_export.cpp
    src/core/export/json_export.cpp
    src/core/export/text_export.cpp
    src/core/export/html_export.cpp)
target_include_directories(pchc_core PUBLIC src)
target_link_libraries(pchc_core PUBLIC pchc_options)

# ---------------------------------------------------------------------------
# Windows application
# ---------------------------------------------------------------------------
if(WIN32)
    configure_file(src/app/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/app/version.h @ONLY)

    add_executable(pc-health-check WIN32
        src/app/main.cpp
        src/app/resources.rc
        src/collectors/registry.cpp
        src/ui/main_window.cpp
        src/ui/list_view.cpp
        src/ui/status_icons.cpp
        src/platform/dpi.cpp
        src/platform/elevation.cpp
        src/platform/files.cpp
        src/platform/clipboard.cpp
        src/ui/report_save.cpp)
    target_include_directories(pc-health-check PRIVATE src ${CMAKE_CURRENT_BINARY_DIR}/generated)
    target_compile_definitions(pc-health-check PRIVATE
        UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000000)
    target_link_libraries(pc-health-check PRIVATE pchc_core comctl32 uxtheme ole32 shell32 comdlg32)

    if(MSVC)
        # MSVC merges .manifest sources into the embedded manifest.
        target_sources(pc-health-check PRIVATE src/app/app.manifest)
        target_link_options(pc-health-check PRIVATE
            # Resolve static imports from System32 only (DLL planting protection for a
            # portable exe that typically runs from a Downloads folder).
            /DEPENDENTLOADFLAG:0x800
            $<$<NOT:$<CONFIG:Debug>>:/OPT:REF /OPT:ICF>)
    else()
        # windres has no manifest merging: embed it as RT_MANIFEST from the .rc file.
        set_source_files_properties(src/app/resources.rc PROPERTIES COMPILE_DEFINITIONS PCHC_RC_EMBED_MANIFEST)
        target_link_options(pc-health-check PRIVATE
            -municode -static -static-libgcc -static-libstdc++ -Wl,--gc-sections
            $<$<NOT:$<CONFIG:Debug>>:-s>)
    endif()
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(PCHC_BUILD_TESTS)
    enable_testing()
    add_executable(pchc_core_tests tests/main.cpp tests/core_tests.cpp tests/runner_tests.cpp
        tests/encoding_tests.cpp
        tests/timefmt_tests.cpp
        tests/json_export_tests.cpp
        tests/export_common_tests.cpp
        tests/text_export_tests.cpp
        tests/html_export_tests.cpp)
    target_include_directories(pchc_core_tests PRIVATE tests)
    target_link_libraries(pchc_core_tests PRIVATE pchc_core)
    add_test(NAME core COMMAND pchc_core_tests)
endif()
