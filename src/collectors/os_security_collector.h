// Windows servicing and protection: pending restart, component store and sfc results from
// CBS.log, Windows Update, antivirus and Defender, firewall, UAC, core isolation, SMBv1,
// BitLocker, activation, restore points and temp folder sizes. Read-only: results of things
// that already ran; nothing is started, repaired or changed.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createOsSecurityCollector();

}  // namespace pchc
