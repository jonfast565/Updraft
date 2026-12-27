// +--------------------------------------------------------------------------------------------------+
// | File:        ShelfView.h                                                                         |
// | Description: The tab "Get Software": Windows' own list control, as icons or as a list, what      |
// |              narrows it down above it, and the chosen package below.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ClientProcess.h"
#include "updraft/legacy/Contents.h"

#include <map>
#include <string>
#include <windows.h>

#include <commctrl.h>

namespace updraft::win9x
{

// The tab "Get Software": Windows' own list control, as icons or as a list, what narrows it down above it, and the
// chosen package below.
class ShelfView
{
public:
    ShelfView(legacy::Contents& contents, const ClientProcess& files, const std::string& folder)
        : m_contents(contents),
          m_files(files),
          m_settings(folder + "\\updraft.ini")
    {}

    void setUp(HWND window);
    void show(bool visible);
    void read();                      // the contents are new
    void fill();                      // they are arranged otherwise
    void showChosen();                // what is said about it and which buttons rest
    bool command(int id, int what);   // true: it was one of its own
    bool notified(const NMHDR& what); // true: something else is chosen
    HWND list() const;

private:
    void addColumns();
    void addFilters();
    void addRow(int number, const legacy::Contents::Row& row);
    void setIcons(bool icons);
    void sort(int column);
    void showAll();
    void enter();
    std::string label(const legacy::View::Package& p) const;
    int picture(const legacy::View::Package& p);
    void addPicture(const std::string& bytes);
    void marks() const; // in the menu

    HWND item(int id) const { return GetDlgItem(m_window, id); }

    LRESULT send(int id, UINT message, WPARAM w = 0, LPARAM l = 0) const
    {
        return SendMessageA(item(id), message, w, l);
    }

    legacy::Contents& m_contents;
    const ClientProcess& m_files;
    std::string m_settings; // where the view is remembered
    HWND m_window = nullptr;
    HIMAGELIST m_large = nullptr;
    HIMAGELIST m_small = nullptr;
    std::map<std::string, int> m_pictures; // by hash, category and mark: the number in both lists
    int m_wide = 0;                        // of the text below an icon, in pixels
    bool m_filling = false;                // the controls change because the program fills them
};

} // namespace updraft::win9x
