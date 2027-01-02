// +--------------------------------------------------------------------------------------------------+
// | File:        ClientLock.h                                                                        |
// | Description: One client at a time.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtSystem.h"

#include <windows.h>

namespace updraft::win9x
{

// One client at a time. Windows lets go of the lock when the program ends, however that happens.
class ClientLock
{
public:
    explicit ClientLock(int patience) // seconds
    {
        constexpr int kTries = 10; // in each: whoever only asks the server is soon done
        for (int left = patience * kTries; !take() && left > 0; --left)
        {
            Sleep(1000 / kTries);
        }
    }

    ~ClientLock()
    {
        if (m_mutex)
        {
            CloseHandle(m_mutex);
        }

        if (m_window)
        {
            DestroyWindow(m_window);
        }
    }

    ClientLock(const ClientLock&) = delete;
    ClientLock& operator=(const ClientLock&) = delete;

    explicit operator bool() const { return m_mine; }

private:
    bool take() // no mutex: someone else's program holds it
    {
        if (NtSystem::win31())
        {
            return takeWindow();
        }

        m_mutex = CreateMutexA(nullptr, FALSE, NtSystem::lockName());
        m_mine = m_mutex && GetLastError() != ERROR_ALREADY_EXISTS;

        if (m_mine || !m_mutex)
        {
            return m_mine;
        }

        CloseHandle(m_mutex);
        m_mutex = nullptr;
        return false;
    }

    bool takeWindow() // Windows 3.1 has no mutexes; a window that is never shown ends with its program, too
    {
        if (!FindWindowA("STATIC", NtSystem::lockName()))
        {
            m_window = CreateWindowA("STATIC", NtSystem::lockName(), WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                     GetModuleHandleA(nullptr), nullptr);
        }

        return m_mine = m_window != nullptr;
    }

    HANDLE m_mutex = nullptr;
    HWND m_window = nullptr;
    bool m_mine = false;
};

} // namespace updraft::win9x
