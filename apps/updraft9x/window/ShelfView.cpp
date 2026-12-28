#include "ShelfView.h"

#include "ListLook.h"
#include "Look.h"
#include "resource.h"
#include "SystemDll.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/SoftwareIcons.h"
#include "updraft/model/SoftwareIcon.h"

namespace updraft::win9x
{

using legacy::Contents;
using legacy::Shelf;
using legacy::SoftwareIcons;

namespace
{

constexpr int kControls[] =
{
    IDC_FILTER, IDC_FILTER_STATE, IDC_FILTER_PUBLISHER, IDC_ICONS, IDC_AS_LIST, IDC_SHELF, IDC_ABOUT, IDC_PACKAGE,
    IDC_FIRST, IDM_REMOVE
};
constexpr int kLeastSpacing = 100;
constexpr int kHighSpacing = 66;
constexpr int kMostWaiting = 32;
constexpr int kOpenFilter = 180;

}

HWND ShelfView::list() const
{
    return item(IDC_SHELF);
}

void ShelfView::setUp(HWND window)
{
    m_window = window;
    Look::sink(item(IDC_SHELF));
    ListLook::wholeRows(item(IDC_SHELF));

    for (int i = 0; i < Shelf::kFilters; ++i)
    {
        send(IDC_FILTER + i, CB_SETDROPPEDWIDTH, kOpenFilter); // wider than the field: names are long
    }

    // Not every Windows can set how far apart icons are; the message then answers 0.
    RECT inside;

    GetClientRect(list(), &inside);

    const int room = int(inside.right) - GetSystemMetrics(SM_CXVSCROLL);
    const int spacing = room / (room / kLeastSpacing > 0 ? room / kLeastSpacing : 1);

    m_wide = send(IDC_SHELF, LVM_SETICONSPACING, 0, MAKELONG(spacing, kHighSpacing)) != 0
                 ? spacing
                 : GetSystemMetrics(SM_CXICONSPACING);

    if (const auto make = SystemDll::find<decltype(::ImageList_Create)>("comctl32.dll", "ImageList_Create"))
    {
        m_large = make(SoftwareIcon::kLarge, SoftwareIcon::kLarge, ILC_COLORDDB, kMostWaiting,
                       kMostWaiting); // the list control ends them with itself
        m_small = make(SoftwareIcon::kSmall, SoftwareIcon::kSmall, ILC_COLORDDB, kMostWaiting, kMostWaiting);
    }

    send(IDC_SHELF, LVM_SETIMAGELIST, LVSIL_NORMAL, reinterpret_cast<LPARAM>(m_large));
    send(IDC_SHELF, LVM_SETIMAGELIST, LVSIL_SMALL, reinterpret_cast<LPARAM>(m_small));

    char view[8];

    GetPrivateProfileStringA("Window", "Software", "icons", view, sizeof view, m_settings.c_str());
    m_contents.shelf().icons(std::string(view) != "list");
    setIcons(m_contents.shelf().icons());
}

void ShelfView::show(bool visible)
{
    for (const int id : kControls)
    {
        ShowWindow(item(id), visible ? SW_SHOWNA : SW_HIDE);
    }

    if (visible)
    {
        showChosen();
    }
}

void ShelfView::read()
{
    std::map<std::string, int> kept; // one that was drawn for want of a picture is looked for again

    for (const auto& [key, number] : m_pictures)
    {
        if (key[0] == '+')
        {
            kept.insert({ key, number });
        }
    }

    m_pictures = std::move(kept);
    addFilters();
    fill();
}

void ShelfView::addFilters()
{
    m_filling = true;

    for (int i = 0; i < Shelf::kFilters; ++i)
    {
        send(IDC_FILTER + i, CB_RESETCONTENT);

        for (const std::string& name : m_contents.shelf().choices(Shelf::By(i)))
        {
            send(IDC_FILTER + i, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        }

        send(IDC_FILTER + i, CB_SETCURSEL, WPARAM(m_contents.shelf().filter(Shelf::By(i))));
    }

    m_filling = false;
}

// Another style is all it takes: the control shows the same entries.
void ShelfView::setIcons(bool icons)
{
    m_contents.shelf().icons(icons);
    WritePrivateProfileStringA("Window", "Software", icons ? "icons" : "list", m_settings.c_str());
    CheckRadioButton(m_window, IDC_ICONS, IDC_AS_LIST, icons ? IDC_ICONS : IDC_AS_LIST);
    m_filling = true;
    send(IDC_SHELF, LVM_DELETEALLITEMS);

    STYLESTRUCT style = { DWORD(GetWindowLongA(list(), GWL_STYLE)), 0 };
    style.styleNew = (style.styleOld & ~DWORD(LVS_TYPEMASK)) | (icons ? LVS_ICON : LVS_REPORT);

    SetWindowLongA(list(), GWL_STYLE, long(style.styleNew));
    send(IDC_SHELF, WM_STYLECHANGED, WPARAM(GWL_STYLE),
         reinterpret_cast<LPARAM>(&style)); // Windows tells that only to programs made for 4.0
    m_filling = false;
    addColumns();
    fill();
}

void ShelfView::addColumns()
{
    while (send(IDC_SHELF, LVM_DELETECOLUMN))
    {
    }

    int n = 0;
    for (const Contents::Column& c : Contents::columns(Contents::Tab::Software))
    {
        LVCOLUMNA column = {};
        column.mask = LVCF_TEXT | LVCF_SUBITEM;
        column.pszText = const_cast<char*>(c.title);
        column.iSubItem = n;

        send(IDC_SHELF, LVM_INSERTCOLUMNA, WPARAM(n++), reinterpret_cast<LPARAM>(&column));
    }
}

void ShelfView::fill()
{
    const Shelf& shelf = m_contents.shelf();

    m_filling = true;

    std::vector<int> percents;

    if (!shelf.icons())
    {
        for (const Contents::Column& column : Contents::columns(Contents::Tab::Software))
        {
            percents.push_back(column.percent);
        }
    }

    ListLook::columns(list(), percents);
    send(IDC_SHELF, WM_SETREDRAW, FALSE);
    send(IDC_SHELF, LVM_DELETEALLITEMS);

    int n = 0;

    for (const Contents::Row& row : m_contents.rows(Contents::Tab::Software))
    {
        addRow(n++, row);
    }

    if (shelf.icons())
    {
        send(IDC_SHELF, LVM_ARRANGE, LVA_DEFAULT);
    }

    const int chosen = shelf.row(), row = chosen < 0 ? 0 : chosen;
    LVITEMA mark = {};
    mark.stateMask = LVIS_SELECTED | LVIS_FOCUSED;
    mark.state = chosen < 0 ? LVIS_FOCUSED : LVIS_SELECTED | LVIS_FOCUSED;

    if (row < n)
    {
        send(IDC_SHELF, LVM_SETITEMSTATE, WPARAM(row), reinterpret_cast<LPARAM>(&mark));
    }

    if (row < n)
    {
        send(IDC_SHELF, LVM_ENSUREVISIBLE, WPARAM(row), FALSE);
    }

    send(IDC_SHELF, WM_SETREDRAW, TRUE);
    ListLook::stretch(list(), int(percents.size()));
    InvalidateRect(list(), nullptr, TRUE);
    m_filling = false;
    marks();
    showChosen();
}

void ShelfView::addRow(int number, const Contents::Row& row)
{
    const Shelf& shelf = m_contents.shelf();
    LVITEMA cell = {};
    cell.iItem = number;
    const legacy::View::Package& package = shelf.at(number);
    cell.iImage = picture(package);

    for (const std::string& text : row)
    {
        const std::string shown = shelf.icons() ? label(package) : text;

        cell.mask = cell.iSubItem == 0 ? LVIF_TEXT | LVIF_IMAGE : LVIF_TEXT;
        cell.pszText = const_cast<char*>(shown.c_str());
        send(IDC_SHELF, cell.iSubItem == 0 ? LVM_INSERTITEMA : LVM_SETITEMA, 0, reinterpret_cast<LPARAM>(&cell));
        ++cell.iSubItem;

        if (shelf.icons())
        {
            break;
        }
    }
}

// Two lines under the icon: the name and how it stands, or a long name where a mark says that.
std::string ShelfView::label(const legacy::View::Package& p) const
{
    const HDC on = GetDC(list());
    const HGDIOBJ before = SelectObject(on, reinterpret_cast<HGDIOBJ>(send(IDC_SHELF, WM_GETFONT)));

    const auto fits = [&](const std::string& s)
    {
        SIZE size = {};

        GetTextExtentPointA(on, s.data(), int(s.size()), &size);
        return size.cx <= m_wide - 10;
    };

    std::vector<std::string> lines = p.said().empty() ? Shelf::wrapped(p.name, fits) : std::vector{ p.name, p.said() };

    for (std::string& line : lines)
    {
        line = ListLook::fitted(line, fits);
    }

    SelectObject(on, before);
    ReleaseDC(list(), on);
    return base::Text::join(lines, "\n");
}

int ShelfView::picture(const legacy::View::Package& p)
{
    const std::string mark = "/" + std::to_string(int(p.mark()));
    const std::string own = "+" + p.icon + mark;
    const std::string plain = "-" + p.icon + p.top + mark;

    for (const std::string& key : { own, plain })
    {
        if (const auto it = m_pictures.find(key); it != m_pictures.end())
        {
            return it->second;
        }
    }

    const std::string kept =
        p.icon.empty()
            ? std::string()
            : m_files.file((std::string(SoftwareIcons::kFolder) + "\\" + SoftwareIcons::file(p.icon)).c_str());
    const std::string bytes = SoftwareIcons::picture(kept, p.icon, p.top);
    const auto count = SystemDll::find<decltype(::ImageList_GetImageCount)>("comctl32.dll", "ImageList_GetImageCount");
    const int number = m_large && count ? count(m_large) : 0;

    addPicture(SoftwareIcons::marked(bytes, p.mark()));
    return m_pictures[bytes == kept ? own : plain] = number;
}

void ShelfView::addPicture(const std::string& bytes)
{
    const auto add = SystemDll::find<decltype(::ImageList_Add)>("comctl32.dll", "ImageList_Add");

    if (!add || !m_large || !m_small)
    {
        return;
    }

    const COLORREF paper = GetSysColor(COLOR_WINDOW);
    const HDC screen = GetDC(nullptr);

    const auto colours = GetDeviceCaps(screen, BITSPIXEL) * GetDeviceCaps(screen, PLANES) <= 8
                             ? SoftwareIcons::Colours::Sixteen
                             : SoftwareIcons::Colours::All;
    for (const HIMAGELIST to : { m_large, m_small })
    {
        const int side = to == m_large ? SoftwareIcon::kLarge : SoftwareIcon::kSmall;
        std::string pixels =
            SoftwareIcons::on(bytes, side, { GetRValue(paper), GetGValue(paper), GetBValue(paper), 255 }, colours);

        for (std::size_t i = 0; i + 2 < pixels.size(); i += 3)
        {
            std::swap(pixels[i], pixels[i + 2]); // Windows has blue first
        }

        BITMAPINFO info = {};
        info.bmiHeader.biSize = sizeof info.bmiHeader;
        info.bmiHeader.biWidth = side;
        info.bmiHeader.biHeight = -side; // from the top
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 24; // both sides are a multiple of four, so rows need no filling up
        const HBITMAP picture = CreateDIBitmap(screen, &info.bmiHeader, CBM_INIT, pixels.data(), &info, DIB_RGB_COLORS);

        if (picture)
        {
            add(to, picture, nullptr);
        }

        if (picture)
        {
            DeleteObject(picture);
        }
    }

    ReleaseDC(nullptr, screen);
}

void ShelfView::showChosen()
{
    const Contents::Detail detail = m_contents.detail(Contents::Tab::Software);
    const Contents::Button first = m_contents.mainButton(Contents::Tab::Software);

    SetDlgItemTextA(m_window, IDC_ABOUT, base::Text::replaceAll(detail.title, "&", "&&").c_str());
    SetDlgItemTextA(m_window, IDC_PACKAGE, detail.text.c_str());
    SetDlgItemTextA(m_window, IDC_FIRST,
                    first.title.empty()       ? "&Install"
                    : first.title == "Update" ? "Up&date"
                                              : ("&" + first.title).c_str());

    const struct
    {
        int id;
        bool can;
    } buttons[] =
    {
        { IDC_FIRST, !first.title.empty() && m_contents.can(first.action) },
        { IDM_REMOVE, m_contents.can(Contents::Action::Remove) }
    };

    for (const auto& b : buttons)
    {
        if (!b.can && GetFocus() == item(b.id))
        {
            SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(list()), TRUE); // a resting button would swallow every key
        }

        EnableWindow(item(b.id), b.can);
    }
}

void ShelfView::marks() const
{
    const Shelf& shelf = m_contents.shelf();
    const HMENU menu = GetMenu(m_window);

    for (UINT id = IDM_ICONS; id <= IDM_AS_LIST; ++id)
    {
        CheckMenuItem(menu, id, (id == IDM_ICONS) == shelf.icons() ? MF_CHECKED : MF_UNCHECKED);
    }

    for (UINT id = IDM_BY_NAME; id <= IDM_BY_STATE; ++id)
    {
        CheckMenuItem(menu, id, int(id - IDM_BY_NAME) == shelf.sorted() ? MF_CHECKED : MF_UNCHECKED);
    }
}

void ShelfView::sort(int column)
{
    m_contents.shelf().sort(column);
    fill();
}

void ShelfView::showAll()
{
    m_contents.shelf().showAll();
    SetDlgItemTextA(m_window, IDC_SEEK, "");
    addFilters();
    fill();
}

// Enter never installs by itself: it goes from the search to the list and from there to the button.
void ShelfView::enter()
{
    const HWND at = GetFocus();

    if (at == list() && IsWindowEnabled(item(IDC_FIRST)))
    {
        SendMessageA(m_window, WM_NEXTDLGCTL, WPARAM(item(IDC_FIRST)), TRUE);
    }

    if (at != item(IDC_SEEK) || m_contents.shelf().count() == 0)
    {
        return;
    }

    if (m_contents.shelf().row() < 0)
    {
        m_contents.choose(0);
    }

    fill();
    SetFocus(list());
}

bool ShelfView::command(int id, int what)
{
    if (id >= IDC_FILTER && id < IDC_FILTER + Shelf::kFilters)
    {
        if (what == CBN_SELCHANGE && !m_filling)
        {
            m_contents.shelf().filter(Shelf::By(id - IDC_FILTER), int(send(id, CB_GETCURSEL))), fill();
        }

        return true;
    }

    if (id == IDC_ICONS || id == IDC_AS_LIST)
    {
        if (what == BN_CLICKED && m_contents.shelf().icons() != (id == IDC_ICONS))
        {
            setIcons(id == IDC_ICONS);
        }

        return true;
    }

    if (id == IDM_ICONS || id == IDM_AS_LIST)
    {
        return setIcons(id == IDM_ICONS), true;
    }

    if (id >= IDM_BY_NAME && id <= IDM_BY_STATE)
    {
        return sort(id - IDM_BY_NAME), true;
    }

    if (id == IDM_SHOW_ALL)
    {
        return showAll(), true;
    }

    return id == IDOK && (enter(), true);
}

bool ShelfView::notified(const NMHDR& what)
{
    if (what.idFrom != IDC_SHELF || m_filling)
    {
        return false;
    }

    ListLook::notified(what);

    const auto& row = reinterpret_cast<const NMLISTVIEW&>(what);

    if (what.code == LVN_COLUMNCLICK)
    {
        sort(row.iSubItem);
    }

    if (what.code != LVN_ITEMCHANGED || !((row.uNewState ^ row.uOldState) & LVIS_SELECTED))
    {
        return false;
    }

    m_contents.choose(int(send(IDC_SHELF, LVM_GETNEXTITEM, WPARAM(-1), LVNI_SELECTED)));
    showChosen();
    return true;
}

} // namespace updraft::win9x
