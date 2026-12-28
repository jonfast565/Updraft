// +--------------------------------------------------------------------------------------------------+
// | File:        WizardWindow.h                                                                      |
// | Description: The one window of the installer and the uninstaller.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>
#include <windows.h>

#include "updraft/legacy/SetupWork.h"

namespace updraft::win9x
{

// The one window of the installer and the uninstaller. Each says what its pages show; this draws them.
class WizardWindow
{
public:
    explicit WizardWindow(HINSTANCE program)
        : m_program(program)
    {}

    virtual ~WizardWindow() = default;
    WizardWindow(const WizardWindow&) = delete;
    WizardWindow& operator=(const WizardWindow&) = delete;

    bool run(HWND behind); // until it is closed; false when Windows can't open it

protected:
    virtual void show() = 0; // the page as it is now
    virtual void goOn() = 0;

    virtual void goBack() {}

    virtual bool mayClose() const = 0;
    virtual void changed(int control, int what) = 0; // a tick, a text, another button

    HWND window() const { return m_window; }

    HWND control(int id) const { return GetDlgItem(m_window, id); }

    void say(int id, const std::string& text) const; // only when it is another one: nothing flickers
    std::string typed(int id) const;
    void visible(int id, bool is) const;
    void enable(int id, bool is) const;

    void tick(int id, bool is) const { SendMessageA(control(id), BM_SETCHECK, is ? BST_CHECKED : BST_UNCHECKED, 0); }

    bool ticked(int id) const { return SendMessageA(control(id), BM_GETCHECK, 0, 0) == BST_CHECKED; }

    void hidePage() const; // all but the title, the text and the buttons
    void showBars(bool is) const;
    void showWork(const legacy::SetupWork& work) const;

    void close() const { DestroyWindow(m_window); }

    void pump() const; // other programs and this window go on while it works
    void warn(const std::string& text) const;

private:
    static LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l);
    bool handle(UINT message, WPARAM w);
    void command(int id, int what);
    void opened(HWND window);
    void paintSide() const;

    HINSTANCE m_program;
    HWND m_window = nullptr;
    HFONT m_bold = nullptr;
    bool m_filling = false;
    static inline WizardWindow* s_open = nullptr;
};

} // namespace updraft::win9x
