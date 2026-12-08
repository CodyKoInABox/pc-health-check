// Read-only view of the Service Control Manager: it opens the manager with
// SC_MANAGER_ENUMERATE_SERVICE and each service with SERVICE_QUERY_CONFIG only, so nothing here
// can start, stop, configure or delete a service. Anything Windows refuses is returned as a
// reason on that service, never as a guess.
#pragma once

#include <atomic>
#include <vector>

#include "core/result.h"
#include "core/services/service_info.h"

namespace pchc::platform {

// Every Win32 service (own-process and shared-process), per-user template and instance entries
// marked. The status comes from EnumServicesStatusEx (the same SERVICE_STATUS_PROCESS that
// QueryServiceStatusEx returns); the configuration from QueryServiceConfig and QueryServiceConfig2
// (delayed start, triggers); the executable is looked up on disk with GetFileAttributes.
Result<std::vector<services::ServiceSnapshot>> scanServices(const std::atomic<bool>* cancel = nullptr);

}  // namespace pchc::platform
