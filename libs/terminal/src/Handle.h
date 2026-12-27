// +--------------------------------------------------------------------------------------------------+
// | File:        Handle.h                                                                            |
// | Description: Windows: a handle that is closed when it goes out of scope.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <windows.h>

namespace updraft::terminal
{

class Handle
{
public:
    Handle() = default;

    ~Handle() { close(); }

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    HANDLE get() const { return m_h; }

    HANDLE* put() { return &m_h; }

    void set(HANDLE h)
    {
        close();
        m_h = h;
    }

    void close()
    {
        if (m_h && m_h != INVALID_HANDLE_VALUE)
        {
            CloseHandle(m_h);
        }

        m_h = nullptr;
    }

private:
    HANDLE m_h = nullptr;
};

} // namespace updraft::terminal
