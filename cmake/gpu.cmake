# Sources of the GPU collector (DXGI, SetupAPI display devices, NVML, AMD/Intel status),
# kept apart from the main source lists so parallel work on other collectors does not collide.
# Included last from the top-level CMakeLists.txt, after the targets exist.
target_sources(pchc_core PRIVATE
    src/core/gpu/nvml_reader.cpp
    src/core/gpu/pci.cpp
    src/core/gpu/gpu_report.cpp
    src/core/gpu/labels.cpp
    src/core/rules/gpu.cpp)

if(TARGET pchc_core_tests)
    target_sources(pchc_core_tests PRIVATE
        tests/nvml_reader_tests.cpp
        tests/gpu_pci_tests.cpp
        tests/gpu_report_tests.cpp
        tests/gpu_rules_tests.cpp)
endif()

if(TARGET pchc_platform)
    target_sources(pchc_platform PRIVATE
        src/platform/dxgi_adapters.cpp
        src/platform/device_props.cpp
        src/platform/display_devices.cpp
        src/platform/nvml.cpp)
    # dxgi.dll / d3d12.dll / nvml.dll are loaded at run time; SetupAPI is always present.
    target_link_libraries(pchc_platform PUBLIC setupapi)
endif()

if(TARGET pc-health-check)
    target_sources(pc-health-check PRIVATE src/collectors/gpu_collector.cpp)
endif()
