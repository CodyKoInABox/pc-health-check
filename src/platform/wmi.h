// Read-only WMI (CIM) client over raw COM: IWbemLocator / IWbemServices, no .NET, no
// wmic.exe, no PowerShell. Only SELECT-style WQL queries are exposed; there is no way to
// call methods, create instances or write properties.
#pragma once

#include <windows.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/model.h"
#include "core/result.h"
#include "platform/com.h"

struct IWbemServices;

namespace pchc::platform {

// One result object: its non-system properties in the order WMI returned them.
//
// Values map to the core Value type:
//   booleans -> bool, all integer types -> int64 (CIM uint64 above INT64_MAX stays a decimal
//   string), reals -> double, strings/CIM_DATETIME -> wstring (use parseCimDateTime for the
//   latter), arrays -> one wstring "a; b; c", NULL -> Unavailable{"provider returned no value"}.
// A property the provider left empty is therefore "unavailable", never 0 or "".
struct WmiRow {
    std::vector<std::pair<std::wstring, Value>> properties;

    // Case-insensitive lookup; nullptr if the property is not in the row.
    const Value* find(std::wstring_view name) const;
};

struct WmiQueryOptions {
    std::size_t maxRows = 4096;
    std::uint32_t timeoutMs = 15000;  // Per row fetch, so a stuck provider cannot hang a scan.
};

struct WmiQueryResult {
    std::vector<WmiRow> rows;
    // Non-empty when the result is incomplete (row cap or timeout); rows holds what arrived.
    std::wstring warning;
};

class WmiConnection {
public:
    WmiConnection() = default;
    ~WmiConnection();
    WmiConnection(WmiConnection&&) noexcept;
    WmiConnection& operator=(WmiConnection&&) noexcept;
    WmiConnection(const WmiConnection&) = delete;
    WmiConnection& operator=(const WmiConnection&) = delete;

    // Connects to a namespace, e.g. L"ROOT\\CIMV2" (default), L"ROOT\\WMI",
    // L"ROOT\\Microsoft\\Windows\\Storage". The calling thread needs a ComApartment.
    static Result<WmiConnection> connect(const wchar_t* wmiNamespace = L"ROOT\\CIMV2");

    // Runs a WQL query, e.g. L"SELECT Caption, Version FROM Win32_OperatingSystem".
    Result<WmiQueryResult> query(std::wstring_view wql, const WmiQueryOptions& options = {}) const;

private:
    ComPtr<IWbemServices> services_;
    std::wstring ns_;
};

}  // namespace pchc::platform
