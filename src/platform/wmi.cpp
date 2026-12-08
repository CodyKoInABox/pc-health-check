#include "platform/wmi.h"

#include <wbemidl.h>

#include "core/cim.h"
#include "core/text.h"
#include "platform/win_error.h"

namespace pchc::platform {
namespace {

Value unavailable(const wchar_t* reason) { return Value{Unavailable{reason}}; }

// Applies a client-side security blanket so the proxy impersonates the caller. Failure is not
// fatal for in-process/local use, so the result is ignored.
void setBlanket(IUnknown* proxy) {
    CoSetProxyBlanket(proxy, RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr, RPC_C_AUTHN_LEVEL_CALL,
                      RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
}

bool isWmiTimeout(HRESULT hr) { return hr == WBEM_S_TIMEDOUT; }

// Scalar VARIANT (already dereferenced, not an array) -> Value.
Value scalarToValue(const VARIANT& v, CIMTYPE cimType) {
    switch (V_VT(&v)) {
        case VT_NULL:
        case VT_EMPTY: return unavailable(L"provider returned no value");
        case VT_BOOL: return Value{V_BOOL(&v) != VARIANT_FALSE};
        case VT_I1: return Value{static_cast<std::int64_t>(V_I1(&v))};
        case VT_UI1: return Value{static_cast<std::int64_t>(V_UI1(&v))};
        case VT_I2: return Value{static_cast<std::int64_t>(V_I2(&v))};
        case VT_UI2: return Value{static_cast<std::int64_t>(V_UI2(&v))};
        case VT_I4: return Value{static_cast<std::int64_t>(V_I4(&v))};
        case VT_UI4: return Value{static_cast<std::int64_t>(V_UI4(&v))};
        case VT_INT: return Value{static_cast<std::int64_t>(V_INT(&v))};
        case VT_UINT: return Value{static_cast<std::int64_t>(V_UINT(&v))};
        case VT_I8: return Value{static_cast<std::int64_t>(V_I8(&v))};
        case VT_UI8:
            if (V_UI8(&v) > static_cast<unsigned long long>(INT64_MAX)) return Value{std::to_wstring(V_UI8(&v))};
            return Value{static_cast<std::int64_t>(V_UI8(&v))};
        case VT_R4: return Value{static_cast<double>(V_R4(&v))};
        case VT_R8: return Value{V_R8(&v)};
        case VT_BSTR: {
            const BSTR b = V_BSTR(&v);
            std::wstring s = b ? std::wstring(b, SysStringLen(b)) : std::wstring();
            // WMI marshals 64-bit integers as decimal strings; convert back to numbers.
            if (cimType == CIM_SINT64) {
                if (const auto n = parseInt64(s)) return Value{*n};
            } else if (cimType == CIM_UINT64) {
                if (const auto n = parseUInt64(s)) {
                    if (*n <= static_cast<std::uint64_t>(INT64_MAX)) return Value{static_cast<std::int64_t>(*n)};
                }
            }
            return Value{std::move(s)};
        }
        default: return unavailable(L"property type is not supported (embedded object or custom type)");
    }
}

// Array VARIANT -> "a; b; c" of its elements (each rendered like a scalar).
Value arrayToValue(const VARIANT& v, CIMTYPE cimType) {
    SAFEARRAY* array = V_ARRAY(&v);
    if (!array || SafeArrayGetDim(array) != 1) return unavailable(L"multi-dimensional array is not supported");
    LONG lower = 0, upper = -1;
    if (FAILED(SafeArrayGetLBound(array, 1, &lower)) || FAILED(SafeArrayGetUBound(array, 1, &upper)))
        return unavailable(L"array bounds could not be read");
    const VARTYPE elementType = static_cast<VARTYPE>(V_VT(&v) & VT_TYPEMASK);
    std::vector<std::wstring> parts;
    for (LONG i = lower; i <= upper; ++i) {
        VARIANT element;
        VariantInit(&element);
        bool got = false;
        switch (elementType) {
            case VT_BSTR: {
                BSTR b = nullptr;
                if (SUCCEEDED(SafeArrayGetElement(array, &i, &b))) {
                    V_VT(&element) = VT_BSTR;
                    V_BSTR(&element) = b;
                    got = true;
                }
                break;
            }
            case VT_I4: case VT_UI4: case VT_I2: case VT_UI2: case VT_UI1: case VT_I1: case VT_BOOL: case VT_R8: {
                union { LONG l; ULONG ul; SHORT s; USHORT us; BYTE b; CHAR c; VARIANT_BOOL vb; double d; } raw{};
                if (SUCCEEDED(SafeArrayGetElement(array, &i, &raw))) {
                    V_VT(&element) = elementType;
                    switch (elementType) {
                        case VT_I4: V_I4(&element) = raw.l; break;
                        case VT_UI4: V_UI4(&element) = raw.ul; break;
                        case VT_I2: V_I2(&element) = raw.s; break;
                        case VT_UI2: V_UI2(&element) = raw.us; break;
                        case VT_UI1: V_UI1(&element) = raw.b; break;
                        case VT_I1: V_I1(&element) = raw.c; break;
                        case VT_BOOL: V_BOOL(&element) = raw.vb; break;
                        default: V_R8(&element) = raw.d; break;
                    }
                    got = true;
                }
                break;
            }
            default: break;
        }
        if (!got) {
            VariantClear(&element);
            return unavailable(L"array element type is not supported");
        }
        const Value item = scalarToValue(element, cimType & ~static_cast<CIMTYPE>(CIM_FLAG_ARRAY));
        VariantClear(&element);
        parts.push_back(formatValue(item));
    }
    return Value{join(parts, L"; ")};
}

Value toValue(const VARIANT& v, CIMTYPE cimType) {
    if ((V_VT(&v) & VT_ARRAY) != 0) return arrayToValue(v, cimType);
    return scalarToValue(v, cimType);
}

Result<WmiRow> readRow(IWbemClassObject* object) {
    WmiRow row;
    HRESULT hr = object->BeginEnumeration(WBEM_FLAG_NONSYSTEM_ONLY);
    if (FAILED(hr)) return Result<WmiRow>::fail(L"Reading WMI object properties: " + hresultMessage(hr));
    for (;;) {
        BSTR name = nullptr;
        Variant value;
        CIMTYPE cimType = 0;
        hr = object->Next(0, &name, &value, &cimType, nullptr);
        if (hr == WBEM_S_NO_MORE_DATA) {
            SysFreeString(name);
            break;
        }
        if (FAILED(hr)) {
            SysFreeString(name);
            return Result<WmiRow>::fail(L"Reading a WMI property: " + hresultMessage(hr));
        }
        row.properties.emplace_back(name ? std::wstring(name, SysStringLen(name)) : std::wstring(),
                                    toValue(value.ref(), cimType));
        SysFreeString(name);
    }
    object->EndEnumeration();
    return row;
}

}  // namespace

const Value* WmiRow::find(std::wstring_view name) const {
    for (const auto& [key, value] : properties)
        if (equalsNoCase(key, name)) return &value;
    return nullptr;
}

WmiConnection::~WmiConnection() = default;
WmiConnection::WmiConnection(WmiConnection&&) noexcept = default;
WmiConnection& WmiConnection::operator=(WmiConnection&&) noexcept = default;

Result<WmiConnection> WmiConnection::connect(const wchar_t* wmiNamespace) {
    using Out = Result<WmiConnection>;
    const std::wstring ns = wmiNamespace;
    const std::wstring where = L"WMI namespace " + ns;

    ComPtr<IWbemLocator> locator;
    HRESULT hr = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_IWbemLocator, locator.putVoid());
    if (FAILED(hr)) return Out::fail(L"WMI is not available (creating the locator): " + hresultMessage(hr));

    Bstr path(wmiNamespace);
    if (!path) return Out::fail(where + L": out of memory");
    WmiConnection conn;
    hr = locator->ConnectServer(path.get(), nullptr, nullptr, nullptr, 0, nullptr, nullptr, conn.services_.put());
    if (FAILED(hr)) return Out::fail(where + L": " + hresultMessage(hr));
    setBlanket(conn.services_.get());
    conn.ns_ = ns;
    return conn;
}

Result<WmiQueryResult> WmiConnection::query(std::wstring_view wql, const WmiQueryOptions& options) const {
    using Out = Result<WmiQueryResult>;
    const std::wstring queryText(wql);
    const std::wstring where = L"WMI query \"" + queryText + L"\" in " + ns_;
    if (!services_) return Out::fail(where + L": not connected");

    Bstr language(L"WQL");
    Bstr text(queryText.c_str());
    if (!language || !text) return Out::fail(where + L": out of memory");

    ComPtr<IEnumWbemClassObject> enumerator;
    HRESULT hr = services_->ExecQuery(language.get(), text.get(), WBEM_FLAG_FORWARD_ONLY | WBEM_FLAG_RETURN_IMMEDIATELY,
                                      nullptr, enumerator.put());
    if (FAILED(hr)) return Out::fail(where + L": " + hresultMessage(hr));
    setBlanket(enumerator.get());

    WmiQueryResult result;
    while (result.rows.size() < options.maxRows) {
        ComPtr<IWbemClassObject> object;
        ULONG returned = 0;
        hr = enumerator->Next(static_cast<LONG>(options.timeoutMs), 1, object.put(), &returned);
        if (isWmiTimeout(hr)) {
            result.warning = L"WMI did not answer within " + std::to_wstring(options.timeoutMs) + L" ms; the result is incomplete";
            break;
        }
        if (FAILED(hr)) {
            // A failure mid-enumeration keeps what already arrived; with no rows it is a real failure.
            if (result.rows.empty()) return Out::fail(where + L": " + hresultMessage(hr));
            result.warning = L"WMI enumeration stopped early: " + hresultMessage(hr);
            break;
        }
        if (returned == 0) break;  // WBEM_S_FALSE: no more objects.
        auto row = readRow(object.get());
        if (!row) {
            if (result.rows.empty()) return Out::fail(where + L": " + row.error());
            result.warning = row.error();
            break;
        }
        result.rows.push_back(std::move(row.value()));
    }
    if (result.rows.size() >= options.maxRows && result.warning.empty()) {
        // Only a warning if there is actually more data waiting.
        ComPtr<IWbemClassObject> extra;
        ULONG returned = 0;
        if (SUCCEEDED(enumerator->Next(0, 1, extra.put(), &returned)) && returned != 0)
            result.warning = L"Result capped at " + std::to_wstring(options.maxRows) + L" rows";
    }
    return result;
}

}  // namespace pchc::platform
