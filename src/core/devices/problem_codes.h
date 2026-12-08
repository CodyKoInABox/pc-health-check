// Device Manager problem codes (CM_PROB_*) in plain language.
//
// Windows reports a code per device through CM_Get_DevNode_Status. The codes and their
// meaning are documented by Microsoft ("Device Manager Error Codes" / cfg.h CM_PROB_*). The
// verdict for each code says how directly it shows a malfunction:
//   Confirmed: Windows itself says the device does not work (the driver failed to load or
//              start, the device stopped itself, the driver is blocked or missing files).
//   Possible:  something is wrong or incomplete, but it may be transient or harmless
//              (a restart is pending, a service is disabled, no driver is installed).
//   Info:      the device is off on purpose or in a normal transitional state (disabled by
//              the user or the firmware, being removed or ejected).
#pragma once

#include <cstdint>
#include <string>

#include "core/model.h"

namespace pchc::devices {

enum class ProblemKind : std::uint8_t {
    None,       // Code 0.
    NoDriver,   // Code 28: no driver installed. Reported by its own rule.
    Other,      // Everything else.
};

struct ProblemInfo {
    std::uint32_t code = 0;
    ProblemKind kind = ProblemKind::None;
    Status status = Status::Ok;
    std::wstring name;         // "Windows cannot start this device"
    std::wstring explanation;  // What it means.
    std::wstring advice;       // What the user can try (never done automatically).
    bool known = true;         // False for codes this table has no entry for.
};

// Total: unknown codes get a generic Possible entry that names the number and says plainly
// that this tool has no description for it.
ProblemInfo describeProblem(std::uint32_t code);

}  // namespace pchc::devices
