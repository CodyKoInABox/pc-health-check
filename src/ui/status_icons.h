// Small round status indicators (green / yellow / red / gray, plus blue for plain info),
// drawn at run time so they stay crisp at any DPI and cost no resource bytes.
// Each one carries a glyph (check, !, x, ..., i) so colour is never the only signal.
#pragma once

#include <windows.h>
#include <commctrl.h>

#include "core/model.h"

namespace pchc::ui {

// Image-list index of a status. Matches the order of `Status` so a cast is enough.
constexpr int statusIcon(Status s) noexcept { return static_cast<int>(s); }

// Creates a 16 px (at 96 DPI) image list with one icon per `Status`. The caller owns it.
HIMAGELIST createStatusImageList(int dpi);

// Colour used for the status in the header strip and elsewhere.
COLORREF statusColor(Status s) noexcept;

}  // namespace pchc::ui
