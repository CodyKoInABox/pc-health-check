// What the guide pages show, as plain rows: the window renders a Sheet in a list (bold section
// headers, a status icon per row, details in the pane, Enter opens the target page), and the tests
// check the wording without Windows.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "core/dashboard/dashboard.h"
#include "core/guide/health_summary.h"
#include "core/model.h"

namespace pchc::guide {

struct SheetRow {
    std::wstring what, text, status;           // The three columns.
    std::optional<Status> icon;                // None: no icon.
    std::wstring details;                      // Details pane text.
    std::optional<dashboard::Target> target;   // Page that Enter / double-click opens.
};

struct SheetSection {
    std::wstring title;
    std::wstring meaning;  // Details pane text when the header is selected.
    std::vector<SheetRow> rows;
};

struct Sheet {
    std::vector<SheetSection> sections;
    std::wstring hint;  // Details pane text when nothing is selected.
};

// The Health summary page.
Sheet healthSheet(const Report& report, const HealthSummary& summary);

// "FakerInput Device, Oculus Virtual Gamepad Emulation Bus" or "A, B and 3 more".
std::wstring shortList(const std::vector<std::wstring>& items, std::size_t show = 2);

}  // namespace pchc::guide
