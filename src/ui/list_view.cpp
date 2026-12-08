#include "ui/list_view.h"

#include <commctrl.h>
#include <uxtheme.h>

namespace pchc::ui {

HWND createReportList(HWND parent, int id, std::initializer_list<Column> columns, int dpi) {
    HWND list = CreateWindowExW(WS_EX_CLIENTEDGE, WC_LISTVIEWW, L"",
                                WS_CHILD | WS_TABSTOP | WS_CLIPSIBLINGS | LVS_REPORT | LVS_SINGLESEL |
                                    LVS_SHOWSELALWAYS | LVS_SHAREIMAGELISTS,
                                0, 0, 0, 0, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                GetModuleHandleW(nullptr), nullptr);
    ListView_SetExtendedListViewStyle(list, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER |
                                                LVS_EX_LABELTIP | LVS_EX_HEADERDRAGDROP);
    // The Explorer visual style gives the Windows 7 look: hover and selection highlight,
    // themed header. Harmless (ignored) where the theme is not available.
    SetWindowTheme(list, L"Explorer", nullptr);
    int index = 0;
    for (const Column& c : columns) {
        LVCOLUMNW col{};
        col.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
        col.pszText = const_cast<wchar_t*>(c.title);
        col.cx = MulDiv(c.width, dpi, 96);
        col.iSubItem = index;
        ListView_InsertColumn(list, index, &col);
        ++index;
    }
    return list;
}

void addRow(HWND list, std::initializer_list<std::wstring> cells, int image, LPARAM param) {
    LVITEMW item{};
    item.mask = LVIF_TEXT | LVIF_PARAM | (image != -1 ? LVIF_IMAGE : 0);
    item.iImage = image;
    item.lParam = param;
    item.iItem = ListView_GetItemCount(list);
    int sub = 0;
    for (const std::wstring& text : cells) {
        item.iSubItem = sub;
        item.pszText = const_cast<wchar_t*>(text.c_str());
        if (sub == 0) {
            item.iItem = ListView_InsertItem(list, &item);
            item.mask = LVIF_TEXT;  // Only the first cell carries the image and the parameter.
        } else {
            ListView_SetItem(list, &item);
        }
        ++sub;
    }
}

}  // namespace pchc::ui
