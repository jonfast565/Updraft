// +--------------------------------------------------------------------------------------------------+
// | File:        RowList.h                                                                           |
// | Description: The rows of a page in the window's list.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Contents.h"

#include <vector>
#include <windows.h>

namespace updraft::win9x
{

// The rows of a page in the window's list. Of a page that changes by itself only the cells that changed are drawn.
class RowList
{
public:
    void columns(HWND list, legacy::Contents::Tab tab); // empties it
    void show(std::vector<legacy::Contents::Row> rows, int chosen, bool live);

private:
    LRESULT send(UINT message, WPARAM w = 0, LPARAM l = 0) const { return SendMessageA(m_list, message, w, l); }

    void fill(const std::vector<legacy::Contents::Row>& rows) const;
    bool change(const std::vector<legacy::Contents::Row>& rows) const; // false: others came or went
    void change(std::size_t number, const legacy::Contents::Row& row) const;
    void choose(int row) const;

    HWND m_list = nullptr;
    std::vector<int> m_percents;
    std::vector<legacy::Contents::Row> m_rows;
};

} // namespace updraft::win9x
