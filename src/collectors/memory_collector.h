// The memory collector: installed modules, likely channel layout, commit and page file, and the
// last Windows Memory Diagnostic result.
#pragma once

#include <memory>

#include "core/collector.h"

namespace pchc {

std::unique_ptr<Collector> createMemoryCollector();

}  // namespace pchc
