// +--------------------------------------------------------------------------------------------------+
// | File:        SystemWindow.h                                                                      |
// | Description: Qt says nothing about the system's window behind one of its own, but it gives it    |
// |              the same title.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QWindow>
#include <Application.h>
#include <Window.h>

namespace updraft::ui
{

// Qt says nothing about the system's window behind one of its own, but it gives it the same title.
class SystemWindow
{
public:
    explicit SystemWindow(const QWindow* w);

    ~SystemWindow()
    {
        if (m_window)
        {
            m_window->Unlock();
        }
    }

    SystemWindow(const SystemWindow&) = delete;
    SystemWindow& operator=(const SystemWindow&) = delete;

    BWindow* operator->() const { return m_window; }

    explicit operator bool() const { return m_window; }

private:
    BWindow* m_window = nullptr; // locked
};

} // namespace updraft::ui
