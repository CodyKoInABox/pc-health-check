// Read-only view of the physical network adapters: the interface table's counters and media
// state (GetIfTable2), the IP configuration (GetAdaptersAddresses) and, for connected Wi-Fi
// adapters, the association's signal quality and link rate (Native Wifi API, loaded at run time).
// Nothing here sends a packet or changes a setting; the Wi-Fi network name is masked on the way in.
#pragma once

#include <atomic>
#include <vector>

#include "core/network/adapter_info.h"
#include "core/result.h"

namespace pchc::platform {

// Hardware interfaces only (no loopback, tunnels, virtual switches or filter drivers).
Result<std::vector<network::AdapterSnapshot>> scanNetworkAdapters(const std::atomic<bool>* cancel = nullptr);

}  // namespace pchc::platform
