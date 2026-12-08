// Read-only COM queries: Windows Update Agent history (local, offline), Windows Firewall
// profile states (INetFwPolicy2 getters) and the Explorer BitLocker status property. The
// calling thread needs a ComApartment; the shell query runs on its own STA thread.
#pragma once

#include <vector>

#include "core/os/os_security_report.h"
#include "core/result.h"

namespace pchc::platform {

// Newest `maxEntries` entries of the local update history (IUpdateSearcher::QueryHistory).
Result<std::vector<os::UpdateHistoryEntry>> readUpdateHistory(unsigned maxEntries);

os::FirewallProfiles readFirewallProfiles();

// System.Volume.BitLockerProtection for every fixed drive; works without administrator.
Result<std::vector<os::BitLockerVolume>> readBitLockerFromShell();

}  // namespace pchc::platform
