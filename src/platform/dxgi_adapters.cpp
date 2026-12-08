#include "platform/dxgi_adapters.h"

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_4.h>

#include "platform/dll.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

template <class T>
struct ComPtr {
    T* p = nullptr;
    ComPtr() = default;
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ~ComPtr() {
        if (p) p->Release();
    }
    T** put() { return &p; }
    T* operator->() const { return p; }
    explicit operator bool() const { return p != nullptr; }
};

std::wstring hresultText(HRESULT hr) { return win32ErrorMessage(static_cast<DWORD>(hr)); }

void readMemoryUse(IDXGIAdapter1* adapter, gpu::DxgiAdapter& out) {
    ComPtr<IDXGIAdapter3> a3;
    if (FAILED(adapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void**>(a3.put())))) {
        out.localUsageBytes = out.localBudgetBytes =
            Result<std::uint64_t>::fail(L"This Windows version has no video memory usage query (IDXGIAdapter3)");
        return;
    }
    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    const HRESULT hr = a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
    if (FAILED(hr)) {
        out.localUsageBytes = out.localBudgetBytes =
            Result<std::uint64_t>::fail(L"Video memory usage query failed: " + hresultText(hr));
        return;
    }
    if (info.Budget == 0) {  // Some drivers (and Wine) answer without filling anything in.
        out.localUsageBytes = out.localBudgetBytes =
            Result<std::uint64_t>::fail(L"The driver did not report video memory usage");
        return;
    }
    out.localUsageBytes = static_cast<std::uint64_t>(info.CurrentUsage);
    out.localBudgetBytes = static_cast<std::uint64_t>(info.Budget);
}

using CreateDevice = HRESULT(WINAPI*)(IUnknown*, D3D_FEATURE_LEVEL, REFIID, void**);

void readArchitecture(CreateDevice create, const std::wstring& d3d12Error, IDXGIAdapter1* adapter,
                      gpu::DxgiAdapter& out) {
    if (!create) {
        out.unifiedMemory = Result<bool>::fail(d3d12Error);
        return;
    }
    ComPtr<ID3D12Device> device;
    const HRESULT hr = create(adapter, D3D_FEATURE_LEVEL_11_0, __uuidof(ID3D12Device), reinterpret_cast<void**>(device.put()));
    if (FAILED(hr)) {
        out.unifiedMemory = Result<bool>::fail(L"Direct3D 12 is not available for this adapter: " + hresultText(hr));
        return;
    }
    D3D12_FEATURE_DATA_ARCHITECTURE arch{};
    arch.NodeIndex = 0;
    const HRESULT fr = device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &arch, sizeof arch);
    if (FAILED(fr)) {
        out.unifiedMemory = Result<bool>::fail(L"Direct3D 12 architecture query failed: " + hresultText(fr));
        return;
    }
    out.unifiedMemory = arch.UMA != FALSE;
}

}  // namespace

Result<std::vector<gpu::DxgiAdapter>> listDxgiAdapters() {
    using Result_t = Result<std::vector<gpu::DxgiAdapter>>;
    auto dxgi = DynamicLibrary::loadSystem(L"dxgi.dll");
    if (!dxgi) return Result_t::fail(dxgi.error());
    using CreateFactory = HRESULT(WINAPI*)(REFIID, void**);
    auto createFactory = dxgi->proc<CreateFactory>("CreateDXGIFactory1");
    if (!createFactory) return Result_t::fail(L"dxgi.dll has no CreateDXGIFactory1");
    ComPtr<IDXGIFactory1> factory;
    const HRESULT hr = createFactory(__uuidof(IDXGIFactory1), reinterpret_cast<void**>(factory.put()));
    if (FAILED(hr)) return Result_t::fail(L"DXGI could not be started: " + hresultText(hr));

    // Optional: D3D12 only says whether the GPU shares system memory (integrated).
    auto d3d12 = DynamicLibrary::loadSystem(L"d3d12.dll");
    CreateDevice createDevice = d3d12 ? d3d12->proc<CreateDevice>("D3D12CreateDevice") : nullptr;
    const std::wstring d3d12Error = d3d12 ? L"d3d12.dll has no D3D12CreateDevice" : d3d12.error();

    std::vector<gpu::DxgiAdapter> out;
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> adapter;
        const HRESULT er = factory->EnumAdapters1(i, adapter.put());
        if (er == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(er)) return Result_t::fail(L"Listing graphics adapters failed: " + hresultText(er));
        DXGI_ADAPTER_DESC1 d{};
        if (FAILED(adapter->GetDesc1(&d))) continue;
        gpu::DxgiAdapter a;
        a.description = d.Description;
        a.vendorId = d.VendorId;
        a.deviceId = d.DeviceId;
        a.subsystemId = d.SubSysId;
        a.revision = d.Revision;
        a.dedicatedVideoBytes = d.DedicatedVideoMemory;
        a.dedicatedSystemBytes = d.DedicatedSystemMemory;
        a.sharedSystemBytes = d.SharedSystemMemory;
        a.luidHigh = static_cast<std::uint32_t>(d.AdapterLuid.HighPart);
        a.luidLow = d.AdapterLuid.LowPart;
        a.software = (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        if (!a.software) {
            readMemoryUse(adapter.p, a);
            readArchitecture(createDevice, d3d12Error, adapter.p, a);
        }
        out.push_back(std::move(a));
    }
    return out;
}

}  // namespace pchc::platform
