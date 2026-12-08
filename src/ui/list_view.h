// Thin helpers over the Win32 report-style list view.
#pragma once

#include <windows.h>

#include <initializer_list>
#include <string>

namespace pchc::ui {

struct Column {
    const wchar_t* title;
    int width;  // In 96-DPI pixels.
};

HWND createReportList(HWND parent, int id, std::initializer_list<Column> columns, int dpi);
// `image` is an index into the list's small image list; -1 leaves it unset (only right for
// lists without an image list), I_IMAGENONE shows no image in a list that has one. `param` is stored
// as the item's lParam (the UI uses it to map a row back to a finding).
void addRow(HWND list, std::initializer_list<std::wstring> cells, int image = -1, LPARAM param = 0);

}  // namespace pchc::ui
