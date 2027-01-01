#include "RowList.h"

#include "ListLook.h"

#include <string>
#include <utility>

#include <commctrl.h>

namespace updraft::win9x
{

using legacy::Contents;

void RowList::columns(HWND list, Contents::Tab tab)
{
    m_list = list;
    m_rows.clear();
    m_percents.clear();
    send(LVM_DELETEALLITEMS);

    while (send(LVM_DELETECOLUMN))
    {
    }

    int n = 0;
    for (const Contents::Column& c : Contents::columns(tab))
    {
        LVCOLUMNA column = {};
        column.mask = LVCF_TEXT | LVCF_SUBITEM;
        column.pszText = const_cast<char*>(c.title);
        column.iSubItem = n;

        send(LVM_INSERTCOLUMNA, WPARAM(n++), reinterpret_cast<LPARAM>(&column));
        m_percents.push_back(c.percent);
    }
}

void RowList::show(std::vector<Contents::Row> rows, int chosen, bool live)
{
    if (!live || !change(rows))
    {
        ListLook::columns(m_list, m_percents);
        send(WM_SETREDRAW, FALSE);
        fill(rows);
        choose(chosen);
        send(WM_SETREDRAW, TRUE);
        ListLook::stretch(m_list, int(m_percents.size()));
        InvalidateRect(m_list, nullptr, TRUE);
    }
    else if (send(LVM_GETNEXTITEM, WPARAM(-1), LVNI_SELECTED) != chosen)
    {
        choose(chosen); // two of them may have the same name
    }

    m_rows = std::move(rows);
}

void RowList::fill(const std::vector<Contents::Row>& rows) const
{
    int n = 0;

    send(LVM_DELETEALLITEMS);

    for (const Contents::Row& row : rows)
    {
        LVITEMA cell = {};
        cell.iItem = n++;

        for (const std::string& text : row)
        {
            cell.mask = LVIF_TEXT;
            cell.pszText = const_cast<char*>(text.c_str());
            send(cell.iSubItem == 0 ? LVM_INSERTITEMA : LVM_SETITEMA, 0, reinterpret_cast<LPARAM>(&cell));
            ++cell.iSubItem;
        }
    }
}

void RowList::choose(int row) const
{
    LVITEMA chosen = {};
    chosen.state = chosen.stateMask = LVIS_SELECTED | LVIS_FOCUSED;

    if (row < 0 || row >= send(LVM_GETITEMCOUNT))
    {
        return;
    }

    send(LVM_SETITEMSTATE, WPARAM(row), reinterpret_cast<LPARAM>(&chosen));
    send(LVM_ENSUREVISIBLE, WPARAM(row), FALSE);
}

bool RowList::change(const std::vector<Contents::Row>& rows) const
{
    const auto names = [](const std::vector<Contents::Row>& all)
    {
        std::vector<std::string> out;

        for (const auto& row : all)
        {
            out.push_back(row[0]);
        }

        return out;
    };

    if (rows.empty() || names(rows) != names(m_rows))
    {
        return false;
    }

    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        change(i, rows[i]);
    }

    return true;
}

void RowList::change(std::size_t number, const Contents::Row& row) const
{
    for (std::size_t n = 1; n < row.size(); ++n)
    {
        LVITEMA cell = {};
        cell.iSubItem = int(n);
        cell.pszText = const_cast<char*>(row[n].c_str());

        if (row[n] != m_rows[number][n])
        {
            send(LVM_SETITEMTEXTA, WPARAM(number), reinterpret_cast<LPARAM>(&cell));
        }
    }
}

} // namespace updraft::win9x
