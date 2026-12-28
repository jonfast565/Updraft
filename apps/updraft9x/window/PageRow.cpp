#include "PageRow.h"

#include "Look.h"
#include "resource.h"
#include "updraft/legacy/Contents.h"

#include <commctrl.h>

namespace updraft::win9x
{

using legacy::Contents;

void PageRow::setUp(HWND window)
{
    for (int i = 0; i < Contents::kTabs && !Look::old(); ++i)
    {
        TCITEMA tab = {};
        tab.mask = TCIF_TEXT;
        tab.pszText = const_cast<char*>(Contents::name(Contents::Tab(i)));

        SendDlgItemMessageA(window, IDC_TABS, TCM_INSERTITEMA, WPARAM(i), reinterpret_cast<LPARAM>(&tab));
    }

    show(window, 0);
}

void PageRow::show(HWND window, int page)
{
    if (!Look::old())
    {
        SendDlgItemMessageA(window, IDC_TABS, TCM_SETCURSEL, WPARAM(page), 0);
        return;
    }

    for (int i = 0; i < Contents::kTabs; ++i)
    {
        SendDlgItemMessageA(window, IDC_TAB + i, BM_SETSTATE, i == page, 0);
    }
}

int PageRow::pageOf(int button)
{
    return button >= IDC_TAB && button < IDC_TAB + Contents::kTabs ? button - IDC_TAB : -1;
}

} // namespace updraft::win9x
