// +--------------------------------------------------------------------------------------------------+
// | File:        InstallerWindow.h                                                                   |
// | Description: The installer's one window: the pages of legacy::Installation, or of                |
// |              legacy::Removal, in the look of the system.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NotesPane.h"
#include "SetupHost.h"
#include "SetupSystem.h"
#include "updraft/legacy/Installation.h"
#include "updraft/legacy/Removal.h"
#include "updraft/legacy/SetupWork.h"

#include <Controls.h>
#include <Events.h>
#include <memory>
#include <string>
#include <vector>
#include <Windows.h>

namespace updraft::macos9
{

// The installer's one window: the pages of legacy::Installation, or of legacy::Removal, in the look of the system.
class InstallerWindow
{
    using Page = legacy::Installation::Page;

public:
    static constexpr short kDisks = 200; // the menu of them
    explicit InstallerWindow(const std::string& file);

    void handle(EventRecord& event);

    bool done() const { return m_done; }

    bool mayClose() const { return !m_working; }

    void leave(); // Cancel, or the end

    bool canUninstall() const
    {
        return !m_removal && m_installation.page() == Page::Welcome && m_installation.updates();
    }

    void uninstall();
    std::string opens() const; // the folder of the client to open now, "" = none

private:
    struct Look
    {
        std::string title;
        std::string text;
        std::string next;
        std::string problem;
        bool can = false;
        bool back = false;
        bool finished = false;
        bool worked = false;
    }; // what both have

    Look look() const;
    ControlHandle add(short kind, const Rect& at, const char* title = "", bool small = false) const;
    bool mayOpen() const;                        // the client, at the end: System 6 can't
    static std::string plain(std::string label); // without Windows' marks for keys
    void show();
    void showOptions(bool there);
    void showButtons(const Look& look);
    void see(ControlHandle control, bool there) const;
    void progress(const legacy::SetupWork& work);
    void mouse(EventRecord& event);
    void click(Point at, short modifiers);
    void pressed(ControlHandle control);
    void key(const EventRecord& event);
    void goOn();
    void goBack();
    void showLog();
    void chooseDisk();
    void chooseFleet();
    int disk() const; // of m_disks, that the folder is on
    void activate(bool active);
    void redraw();
    void draw();
    void drawHeader() const;

    SetupHost m_host;
    SetupSystem m_system;
    legacy::Installation m_installation;
    std::unique_ptr<legacy::Removal> m_removal;
    std::vector<std::string> m_disks;
    WindowPtr m_window;
    ControlHandle m_root = nullptr;
    ControlHandle m_text;
    ControlHandle m_starts;
    ControlHandle m_noStart;
    ControlHandle m_joins;
    ControlHandle m_choose;
    ControlHandle m_fleet;
    ControlHandle m_tick; // Open Updraft, or remove the settings too
    ControlHandle m_file; // its name and its bar, then those of all of it
    ControlHandle m_fileBar;
    ControlHandle m_all;
    ControlHandle m_bar;
    ControlHandle m_problem;
    ControlHandle m_uninstall;
    ControlHandle m_showLog;
    ControlHandle m_cancel;
    ControlHandle m_back;
    ControlHandle m_next;
    NotesPane m_log;
    std::string m_header; // the page's title
    bool m_reads = false; // the log is there instead of the page
    bool m_active = true;
    bool m_opens = true;
    bool m_working = false;
    bool m_done = false;
};

} // namespace updraft::macos9
