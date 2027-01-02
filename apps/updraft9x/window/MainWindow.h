// +--------------------------------------------------------------------------------------------------+
// | File:        MainWindow.h                                                                        |
// | Description: The one window: a dialog of Windows' own controls (window.rc), filled from          |
// |              legacy::Contents, and the client doing the work.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "BusyMark.h"
#include "ClientProcess.h"
#include "HelpViewer.h"
#include "ShelfView.h"
#include "Tray.h"
#include "RowList.h"
#include "WinPrograms.h"
#include "resource.h"
#include "updraft/legacy/Contents.h"

#include <map>
#include <string>
#include <vector>
#include <windows.h>

#include <commctrl.h>

namespace updraft::win9x
{

// The one window: a dialog of Windows' own controls (window.rc), filled from legacy::Contents, and the client doing the
// work. Closed, it goes on as an icon beside the clock and checks every hour and when the fleet has something; where
// Windows has no such icon, closing ends it.
class MainWindow
{
public:
    static int run(HINSTANCE program, int show, bool inTray); // inTray: only the icon

private:
    using Action = legacy::Contents::Action;
    using Tab = legacy::Contents::Tab;

    static std::string programFolder();

    explicit MainWindow(std::string folder)
        : m_client(folder),
          m_asker(folder),
          m_folder(folder),
          m_help(folder),
          m_shelf(m_contents, m_client, folder)
    {}

    bool create(HINSTANCE program);
    static INT_PTR CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l);
    bool handle(UINT message, WPARAM w, LPARAM l);
    void setUp();
    void command(int id, int what);
    // true: it was one of these
    bool searchCommand(int id, int what);
    bool actionCommand(int id);
    void menuCommand(int id);
    void perform(Action action); // asks first where it has to
    void open();
    void close();
    void trayMenu();
    void copy();
    void showFilter(legacy::Contents::Filter filter);
    bool notified(const NMHDR& what);

    void openTab(int tab);
    void seek(); // what the field says, in this tab
    void find(); // to the field

    bool seeking() const { return GetFocus() == item(IDC_SEEK); }

    void setEnter();   // what the key does
    HWND list() const; // of this tab
    void addRows();
    bool put(int id, const RECT& at) const;
    int needed(const std::string& text, long width) const;
    void fitList(); // to its new size, with the chosen row in view
    void arrange(); // the list, and below it what is said
    void look();    // at the programs that run now, or at what is done with files
    void stopFiles();
    void endProgram();
    void askForHelp(int subject);
    void subjects(); // the menu of them, at the button

    bool hasButton() const { return m_tab == Tab::Computer || isLive(); }

    bool isLive() const { return m_tab == Tab::Programs || m_tab == Tab::Files; } // what it shows changes by itself

    void text(int id, const std::string& text) const; // when it is another
    void showDetail();                                // about the selected product or package
    void showProgress();
    void showState(); // the status, the progress bars and which buttons rest
    void reload();    // status.ini

    void start(Action action, const std::string& answer = {});
    void watch();      // the client's end
    void ask();        // whether the client that asks the fleet server found something, or starts it
    void stopAsking(); // before another client starts: Windows 3.1 starts none twice, 95 replaces none that runs
    void about() const;
    void help(); // about the open page
    void settings();

    void say(const std::string& what, UINT icon) const { MessageBoxA(m_window, what.c_str(), "Updraft", MB_OK | icon); }

    HWND item(int id) const { return GetDlgItem(m_window, id); }

    LRESULT send(int id, UINT message, WPARAM w = 0, LPARAM l = 0) const
    {
        return SendMessageA(item(id), message, w, l);
    }

    void show(int id, bool visible) const { ShowWindow(item(id), visible ? SW_SHOWNA : SW_HIDE); }

    RECT place(int id) const; // in the window

    HWND m_window = nullptr;
    HINSTANCE m_program = nullptr;
    ClientProcess m_client;
    ClientProcess m_asker; // `watch`
    BusyMark m_mark;
    bool m_asked = true; // it ended without news: not again before the next check
    std::string m_folder;
    Tray m_tray;
    HMENU m_trayMenu = nullptr;
    UINT m_taskbar = 0; // the message of a taskbar that started again
    int m_ready = 0;    // updates that were ready at the last look
    legacy::Contents m_contents;
    HelpViewer m_help;
    ShelfView m_shelf;
    WinPrograms m_programs;
    HMENU m_subjects = nullptr;
    std::map<int, RECT> m_home; // where the controls of the detail are on the first tab
    RowList m_rows;
    Tab m_tab = Tab::Updates;
    bool m_filling = false; // the list changes because the program fills it
    bool m_quiet = false;   // nobody asked for this check
};

} // namespace updraft::win9x
