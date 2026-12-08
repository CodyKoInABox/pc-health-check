// Lists Windows kernel crash dumps (metadata and the header's bug check code only). Files are
// opened read-only with full sharing, and only the first bytes of each are read.
#pragma once

#include <string>

#include "core/events/stability_report.h"

namespace pchc::platform {

// Where Windows writes dumps: CrashControl\MinidumpDir and \DumpFile, or the defaults
// %SystemRoot%\Minidump and %SystemRoot%\MEMORY.DMP. Environment variables are expanded.
struct DumpLocations {
    std::wstring minidumpDir;
    std::wstring memoryDump;
};
DumpLocations dumpLocations();

// *.dmp in a folder. A folder that does not exist is an empty scan (no dumps were written);
// access denied (the folder is admin-only by default) becomes an error with the reason.
events::DumpScan scanDumpFolder(const std::wstring& folder);

// One dump file; missing is an empty scan, unreadable is an error.
events::DumpScan scanDumpFile(const std::wstring& path);

}  // namespace pchc::platform
