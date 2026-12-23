#pragma once
#include "ClientProcess.h"
#include "updraft/lite/Contents.h"

#include <string>
#include <windows.h>

#include <commctrl.h>

namespace updraft::win9x {

// The one window: a dialog of Windows' own controls (window.rc), filled from lite::Contents, and updraft9x.exe doing the work.
class MainWindow {
public:
    static int run(HINSTANCE program, int show);

private:
    using Action = lite::Contents::Action;
    using Tab = lite::Contents::Tab;

    explicit MainWindow(std::string folder) : m_client(std::move(folder)) {}
    bool create(HINSTANCE program);
    static INT_PTR CALLBACK received(HWND window, UINT message, WPARAM w, LPARAM l);
    bool handle(UINT message, WPARAM w, LPARAM l);
    void setUp();
    void command(int id);
    bool notified(const NMHDR &what);

    void openTab(int tab);
    void addColumns();
    void addRows();
    void showDetail();        // about the selected product
    void showState();         // the status bar, the progress bar and which buttons rest
    void reload();            // status.ini

    void start(Action action);
    void watch();             // the client's end
    void about() const;
    void say(const std::string &what, UINT icon) const { MessageBoxA(m_window, what.c_str(), "Updraft", MB_OK | icon); }

    HWND item(int id) const { return GetDlgItem(m_window, id); }
    LRESULT send(int id, UINT message, WPARAM w = 0, LPARAM l = 0) const { return SendMessageA(item(id), message, w, l); }
    void show(int id, bool visible) const { ShowWindow(item(id), visible ? SW_SHOWNA : SW_HIDE); }
    RECT place(int id) const;            // in the window

    HWND m_window = nullptr;
    HINSTANCE m_program = nullptr;
    ClientProcess m_client;
    lite::Contents m_contents;
    Tab m_tab = Tab::Software;
    bool m_filling = false;              // the list changes because the program fills it
    bool m_quiet = false;                // nobody asked for this check
};

} // namespace updraft::win9x
