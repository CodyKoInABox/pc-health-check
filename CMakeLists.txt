cmake_minimum_required(VERSION 3.21)

project(pc_health_check
    VERSION 0.2.1
    DESCRIPTION "Portable, read-only Windows health check-up"
    LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
# Fully static CRT on MSVC: the exe must run on a clean Windows without VC++ redistributables.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(PCHC_BUILD_TESTS "Build the portable core unit tests" OFF)
option(PCHC_BUILD_TOOLS "Build developer tools (platform probe + Windows smoke test)" OFF)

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
    src/core/cim.cpp
    src/core/model.cpp
    src/core/registry_data.cpp
    src/core/runner.cpp
    src/core/smbios.cpp
    src/core/text.cpp
    src/core/export/encoding.cpp
    src/core/export/timefmt.cpp
    src/core/export/report_export.cpp
    src/core/export/json_export.cpp
    src/core/export/text_export.cpp
    src/core/export/html_export.cpp
    src/core/storage/nvme.cpp
    src/core/storage/descriptors.cpp
    src/core/storage/identity.cpp
    src/core/storage/storage_facts.cpp
    src/core/storage/ata.cpp
    src/core/storage/ata_attributes.cpp)
target_include_directories(pchc_core PUBLIC src)
target_link_libraries(pchc_core PUBLIC pchc_options)

# ---------------------------------------------------------------------------
# Windows application
# ---------------------------------------------------------------------------
if(WIN32)
    configure_file(src/app/version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/app/version.h @ONLY)

    # Windows-only helpers (registry, WMI, firmware tables, ...). Built as a library so every
    # source is compiled by every Windows build, even before a collector uses it.
    add_library(pchc_platform STATIC
        src/platform/com.cpp
        src/platform/dll.cpp
        src/platform/firmware.cpp
        src/platform/registry.cpp
        src/platform/storage.cpp
        src/platform/win_error.cpp
        src/platform/wmi.cpp)
    target_include_directories(pchc_platform PUBLIC src)
    target_compile_definitions(pchc_platform PUBLIC
        UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000000)
    target_link_libraries(pchc_platform PUBLIC pchc_core ole32 oleaut32 advapi32 wbemuuid)

    add_executable(pc-health-check WIN32
        src/app/main.cpp
        src/app/resources.rc
        src/collectors/registry.cpp
        src/collectors/storage_collector.cpp
        src/ui/main_window.cpp
        src/ui/list_view.cpp
        src/ui/status_icons.cpp
        src/platform/dpi.cpp
        src/platform/elevation.cpp
        src/platform/clipboard.cpp
        src/ui/report_save.cpp)
    target_include_directories(pc-health-check PRIVATE src ${CMAKE_CURRENT_BINARY_DIR}/generated)
    target_compile_definitions(pc-health-check PRIVATE
        UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 NTDDI_VERSION=0x0A000000)
    target_link_libraries(pc-health-check PRIVATE pchc_core comctl32 uxtheme ole32 shell32 comdlg32)

    target_link_libraries(pc-health-check PRIVATE pchc_platform)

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
    add_executable(pchc_core_tests tests/main.cpp tests/core_tests.cpp tests/runner_tests.cpp tests/text_tests.cpp tests/smbios_tests.cpp tests/data_tests.cpp
        tests/encoding_tests.cpp
        tests/timefmt_tests.cpp
        tests/json_export_tests.cpp
        tests/export_common_tests.cpp
        tests/text_export_tests.cpp
        tests/html_export_tests.cpp
        tests/nvme_tests.cpp
        tests/storage_descriptor_tests.cpp
        tests/storage_identity_tests.cpp
        tests/storage_facts_tests.cpp
        tests/ata_tests.cpp
        tests/ata_attribute_tests.cpp)
    target_include_directories(pchc_core_tests PRIVATE tests)
    target_link_libraries(pchc_core_tests PRIVATE pchc_core)
    add_test(NAME core COMMAND pchc_core_tests)
endif()

# ---------------------------------------------------------------------------
# Developer tools (not shipped): exercises the Windows helpers against the real OS.
# ---------------------------------------------------------------------------
if(WIN32 AND PCHC_BUILD_TOOLS)
    add_executable(pchc_platform_probe tools/platform_probe.cpp src/platform/elevation.cpp)
    target_link_libraries(pchc_platform_probe PRIVATE pchc_platform shell32)
    if(MSVC)
        target_link_options(pchc_platform_probe PRIVATE /DEPENDENTLOADFLAG:0x800)
    else()
        target_link_options(pchc_platform_probe PRIVATE -municode -static -static-libgcc -static-libstdc++)
    endif()
    if(PCHC_BUILD_TESTS)
        add_test(NAME platform_smoke COMMAND pchc_platform_probe --smoke)
    endif()
endif()

# System overview collector sources (kept in their own file to keep this one short).
include(cmake/system_overview.cmake)

# Rules engine and summary model (see cmake/rules.cmake).
include(cmake/rules.cmake)

# CPU collector sources (see cmake/cpu.cmake).
include(cmake/cpu.cmake)

# Stability collector (see cmake/stability.cmake).
include(cmake/stability.cmake)

# Memory collector sources (see cmake/memory.cmake).
include(cmake/memory.cmake)

# GPU collector (see cmake/gpu.cmake).
include(cmake/gpu.cmake)
# Devices and drivers collector (see cmake/devices.cmake).
include(cmake/devices.cmake)

# OS integrity and security collector (see cmake/os_security.cmake).
include(cmake/os_security.cmake)
# Battery and power collector (see cmake/power.cmake).
include(cmake/power.cmake)

# Configuration and bottlenecks collector (see cmake/config.cmake).
include(cmake/config.cmake)

# Report comparison (see cmake/compare.cmake).
include(cmake/compare.cmake)

# DPI polish (see cmake/dpi.cmake).
include(cmake/dpi.cmake)
# Application icon dependency (see cmake/app_icon.cmake).
include(cmake/app_icon.cmake)

# Opt-in active tests (see cmake/active_tests.cmake).
include(cmake/active_tests.cmake)

# Services collector (see cmake/services.cmake).
include(cmake/services.cmake)

# Network adapter collector (see cmake/network.cmake).
include(cmake/network.cmake)

# Uptime and lifetime collector (see cmake/lifetime.cmake).
include(cmake/lifetime.cmake)

# Overview page model (see cmake/dashboard.cmake).
include(cmake/dashboard.cmake)
include(cmake/guide.cmake)
