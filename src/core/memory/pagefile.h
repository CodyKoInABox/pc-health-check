// Page file configuration (registry "PagingFiles") and usage (Win32_PageFileUsage), decoded.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"

namespace pchc::memory {

enum class PageFileSizing {
    AutomaticAllDrives,  // "?:\pagefile.sys": "Automatically manage paging file size for all drives"
    SystemManaged,       // "C:\pagefile.sys 0 0"
    Custom,              // "C:\pagefile.sys 4096 8192" (MB)
};

struct PageFileSetting {
    std::wstring path;
    PageFileSizing sizing = PageFileSizing::SystemManaged;
    std::uint32_t initialMB = 0, maximumMB = 0;  // Custom only.
};

// HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Memory Management\PagingFiles
// (REG_MULTI_SZ). Empty strings are skipped; an empty result means no page file is configured.
// Entries that cannot be decoded are rejected with the offending text.
Result<std::vector<PageFileSetting>> parsePagingFiles(const std::vector<std::wstring>& entries);

// "Automatic (all drives)", "C:\pagefile.sys, system managed", "D:\pagefile.sys, 4096-8192 MB".
std::wstring describeSetting(const PageFileSetting& s);

struct PageFileUsage {  // One Win32_PageFileUsage row, sizes in MB.
    std::wstring path;
    std::uint32_t allocatedMB = 0, currentMB = 0, peakMB = 0;
};

}  // namespace pchc::memory
