// +--------------------------------------------------------------------------------------------------+
// | File:        PlainWindow.h                                                                       |
// | Description: The one window: which product, into which folder, how far it is, and how it ended.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Job.h"

#include <string>
#include <windows.h>

namespace updraft::plain_setup
{

// The one window: which product, into which folder, how far it is, and how it ended.
class PlainWindow
{
public:
    PlainWindow(HINSTANCE program, Job& job)
        : m_program(program),
          m_job(job)
    {}

    SetupRun::End run();
    static void say(const std::string& title, const std::string& text); // a problem before there is a window

private:
    enum class Page
    {
        Ask,
        Work,
        Done
    };

    static INT_PTR CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l);
    void opened(HWND window);
    void command(int id, int what);
    void goOn();
    void browse();
    void check(); // the folder, as it is typed
    void show(Page page);
    bool progress(int percent);
    void place() const; // in the middle of the screen

    HWND control(int id) const { return GetDlgItem(m_window, id); }

    void visible(int id, bool is) const { ShowWindow(control(id), is ? SW_SHOW : SW_HIDE); }

    HINSTANCE m_program;
    Job& m_job;
    HWND m_window = nullptr;
    HFONT m_bold = nullptr;
    Page m_page = Page::Ask;
    bool m_stops = false;
    SetupRun::End m_end = SetupRun::End::Cancelled;
    static inline PlainWindow* s_open = nullptr;
};

} // namespace updraft::plain_setup
