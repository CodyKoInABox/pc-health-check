#include "platform/security_com.h"

#include <windows.h>

#include <netfw.h>
#include <propvarutil.h>
#include <shobjidl.h>
#include <wuapi.h>

#include <thread>

#include "core/os/decode.h"
#include "platform/com.h"
#include "platform/os_state.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

// CLSIDs spelled out (wuapi.h / netfw.h) so no INITGUID or uuid library entry is needed.
constexpr CLSID kUpdateSession{0x4cb43d7f, 0x7eee, 0x4906, {0x86, 0x98, 0x60, 0xda, 0x1c, 0x38, 0xf2, 0xfe}};
constexpr CLSID kNetFwPolicy2{0xe2b3c97f, 0x6ae1, 0x41ac, {0x81, 0x7a, 0xf6, 0xf9, 0x21, 0x66, 0xd7, 0xdd}};
// PKEY_Volume_BitLockerProtection (propsys.dll schema: System.Volume.BitLockerProtection).
constexpr PROPERTYKEY kBitLockerProtection{{0x2d15a9a1, 0xa556, 0x4189, {0x91, 0xad, 0x02, 0x74, 0x58, 0xf1, 0x1a, 0x07}}, 1717};

std::wstring bstrText(BSTR b) { return b ? std::wstring(b, SysStringLen(b)) : std::wstring(); }

}  // namespace

Result<std::vector<os::UpdateHistoryEntry>> readUpdateHistory(unsigned maxEntries) {
    using R = Result<std::vector<os::UpdateHistoryEntry>>;
    ComPtr<IUpdateSession> session;
    HRESULT hr = CoCreateInstance(kUpdateSession, nullptr, CLSCTX_INPROC_SERVER, __uuidof(IUpdateSession), session.putVoid());
    if (FAILED(hr)) return R::fail(L"Windows Update Agent could not be started: " + hresultMessage(hr));
    ComPtr<IUpdateSearcher> searcher;
    hr = session->CreateUpdateSearcher(searcher.put());
    if (FAILED(hr)) return R::fail(L"Windows Update Agent searcher: " + hresultMessage(hr));
    searcher->put_Online(VARIANT_FALSE);  // History is local; never contact a server.
    LONG total = 0;
    hr = searcher->GetTotalHistoryCount(&total);
    if (FAILED(hr)) return R::fail(L"Windows Update history count: " + hresultMessage(hr));
    std::vector<os::UpdateHistoryEntry> out;
    if (total <= 0) return out;
    ComPtr<IUpdateHistoryEntryCollection> entries;
    hr = searcher->QueryHistory(0, std::min<LONG>(total, static_cast<LONG>(maxEntries)), entries.put());
    if (FAILED(hr)) return R::fail(L"Windows Update history: " + hresultMessage(hr));
    LONG n = 0;
    entries->get_Count(&n);
    for (LONG i = 0; i < n; ++i) {
        ComPtr<IUpdateHistoryEntry> e;
        if (FAILED(entries->get_Item(i, e.put())) || !e) continue;
        os::UpdateHistoryEntry x;
        DATE date = 0;
        if (SUCCEEDED(e->get_Date(&date))) x.dateMs = static_cast<std::int64_t>((date - 25569.0) * 86400000.0);  // UTC
        BSTR title = nullptr;
        if (SUCCEEDED(e->get_Title(&title))) x.title = bstrText(title);
        SysFreeString(title);
        UpdateOperation op{};
        if (SUCCEEDED(e->get_Operation(&op))) x.operation = static_cast<int>(op);
        OperationResultCode rc{};
        if (SUCCEEDED(e->get_ResultCode(&rc))) x.resultCode = static_cast<int>(rc);
        out.push_back(std::move(x));
    }
    return out;
}

os::FirewallProfiles readFirewallProfiles() {
    os::FirewallProfiles f;
    ComPtr<INetFwPolicy2> policy;
    const HRESULT hr = CoCreateInstance(kNetFwPolicy2, nullptr, CLSCTX_INPROC_SERVER, __uuidof(INetFwPolicy2), policy.putVoid());
    if (FAILED(hr)) {
        f.domain = f.privateNetwork = f.publicNetwork =
            Result<bool>::fail(L"Windows Firewall policy could not be opened: " + hresultMessage(hr));
        return f;
    }
    auto read = [&](NET_FW_PROFILE_TYPE2 profile) -> Result<bool> {
        VARIANT_BOOL on = VARIANT_FALSE;
        const HRESULT r = policy->get_FirewallEnabled(profile, &on);
        if (FAILED(r)) return Result<bool>::fail(hresultMessage(r));
        return on != VARIANT_FALSE;
    };
    f.domain = read(NET_FW_PROFILE2_DOMAIN);
    f.privateNetwork = read(NET_FW_PROFILE2_PRIVATE);
    f.publicNetwork = read(NET_FW_PROFILE2_PUBLIC);
    return f;
}

Result<std::vector<os::BitLockerVolume>> readBitLockerFromShell() {
    using R = Result<std::vector<os::BitLockerVolume>>;
    R result = R::fail(L"not collected");
    const std::wstring systemDrive = windowsDirectory().substr(0, 2);
    // Shell items want a single-threaded apartment; keep that away from the collector thread.
    std::thread worker([&] {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
        if (FAILED(init)) {
            result = R::fail(L"COM could not be initialized: " + hresultMessage(init));
            return;
        }
        std::vector<os::BitLockerVolume> out;
        const DWORD drives = GetLogicalDrives();
        for (int i = 0; i < 26; ++i) {
            if (!(drives & (1u << i))) continue;
            const std::wstring root = std::wstring(1, static_cast<wchar_t>(L'A' + i)) + L":\\";
            if (GetDriveTypeW(root.c_str()) != DRIVE_FIXED) continue;
            os::BitLockerVolume v;
            v.drive = root.substr(0, 2);
            v.systemDrive = _wcsicmp(v.drive.c_str(), systemDrive.c_str()) == 0;
            ComPtr<IShellItem2> item;
            HRESULT hr = SHCreateItemFromParsingName(root.c_str(), nullptr, __uuidof(IShellItem2), item.putVoid());
            if (FAILED(hr)) {
                v.status = Result<std::wstring>::fail(hresultMessage(hr));
            } else {
                PROPVARIANT pv;
                PropVariantInit(&pv);
                hr = item->GetProperty(kBitLockerProtection, &pv);
                if (FAILED(hr)) v.status = Result<std::wstring>::fail(hresultMessage(hr));
                else if (pv.vt == VT_I4) v.status = os::bitLockerShellStatusName(pv.lVal);
                else if (pv.vt == VT_UI4) v.status = os::bitLockerShellStatusName(static_cast<std::int64_t>(pv.ulVal));
                else v.status = Result<std::wstring>::fail(L"Windows does not report a BitLocker state for this drive");
                PropVariantClear(&pv);
            }
            out.push_back(std::move(v));
        }
        result = std::move(out);
        CoUninitialize();
    });
    worker.join();
    return result;
}

}  // namespace pchc::platform
