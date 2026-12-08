// Reads a whole file the user picked. Read-only: the file is opened with shared read access
// and never modified.
#pragma once

#include <windows.h>

#include <cstddef>
#include <string>

#include "core/result.h"

namespace pchc::platform {

// Bytes of the file, or the reason it could not be read (including "larger than `maxBytes`").
Result<std::string> readFileBytes(const std::wstring& path, std::size_t maxBytes);

}  // namespace pchc::platform
