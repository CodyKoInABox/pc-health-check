// Graphics adapters as DXGI lists them (name, PCI ids, memory sizes, LUID), the local video
// memory use from IDXGIAdapter3 and whether D3D12 reports a unified-memory (integrated) GPU.
// dxgi.dll and d3d12.dll are loaded from System32 at run time.
#pragma once

#include <vector>

#include "core/gpu/gpu_report.h"
#include "core/result.h"

namespace pchc::platform {

Result<std::vector<gpu::DxgiAdapter>> listDxgiAdapters();

}  // namespace pchc::platform
