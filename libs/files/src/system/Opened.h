// +--------------------------------------------------------------------------------------------------+
// | File:        Opened.h                                                                            |
// | Description: A handle that closes itself.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <utility>
#include <windows.h>

namespace updraft::files
{

// A handle that closes itself.
class Opened
{
public:
    explicit Opened(HANDLE h)
        : m_h(h)
    {}

    ~Opened() { close(); }

    Opened(const Opened&) = delete;
    Opened& operator=(const Opened&) = delete;

    bool ok() const { return m_h != INVALID_HANDLE_VALUE; }

    HANDLE get() const { return m_h; }

    void close()
    {
        if (ok())
        {
            CloseHandle(std::exchange(m_h, INVALID_HANDLE_VALUE));
        }
    }

private:
    HANDLE m_h;
};

} // namespace updraft::files
