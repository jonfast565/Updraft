// +--------------------------------------------------------------------------------------------------+
// | File:        Handle.h                                                                            |
// | Description: Windows: a system handle that closes itself.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>
#include <vector>
#endif

namespace updraft::manage
{

#ifdef _WIN32
class Handle
{
public:
    explicit Handle(HANDLE h)
        : m_h(h == INVALID_HANDLE_VALUE ? nullptr : h)
    {}

    ~Handle()
    {
        if (m_h)
        {
            CloseHandle(m_h);
        }
    }

    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;

    HANDLE get() const { return m_h; }

    explicit operator bool() const { return m_h != nullptr; }

private:
    HANDLE m_h;
};

#endif

} // namespace updraft::manage
