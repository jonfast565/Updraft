// +--------------------------------------------------------------------------------------------------+
// | File:        MainClient.h                                                                        |
// | Description: The client for old Windows from its command line on, allowing only one to run at a  |
// |              time.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtSystem.h"
#include "Win9xHost.h"
#include "updraft/legacy/Cli.h"

#include <cstdio>
#include <string>
#include <vector>
#include <windows.h>

using namespace updraft;

class MainClient
{
public:
    using Words = std::vector<std::string>;

    static int start(const Words& words);

private:
    // One client at a time. Windows lets go of the lock when the program ends, however that happens.
    class Lock
    {
    public:
        explicit Lock(int patience)
        {
            while (!take() && patience-- > 0)
            {
                Sleep(1000);
            }
        }

        ~Lock()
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

        Lock(const Lock&) = delete;
        Lock& operator=(const Lock&) = delete;

        explicit operator bool() const { return m_mine; }

    private:
        bool take() // no mutex: someone else's program holds it
        {
            if (win9x::NtSystem::win31())
            {
                return takeWindow();
            }

            m_mutex = CreateMutexA(nullptr, FALSE, win9x::NtSystem::lockName());
            m_mine = m_mutex && GetLastError() != ERROR_ALREADY_EXISTS;

            if (m_mine || !m_mutex)
            {
                return m_mine;
            }

            CloseHandle(m_mutex);
            m_mutex = nullptr;
            return false;
        }

        bool takeWindow() // Win32s has no mutexes; a window that is never shown ends with its program, too
        {
            if (!FindWindowA("STATIC", win9x::NtSystem::lockName()))
            {
                m_window = CreateWindowA("STATIC", win9x::NtSystem::lockName(), WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                         GetModuleHandleA(nullptr), nullptr);
            }

            return m_mine = m_window != nullptr;
        }

        HANDLE m_mutex = nullptr;
        HWND m_window = nullptr;
        bool m_mine = false;
    };

    static int once(const Words& words) { return in(win9x::Win9xHost::programFolder(), words, 0); }

    static int takeOver(const Words& words);

    static int in(const std::string& folder, const Words& words, int patience);

    static int end(const std::string& why, legacy::Cli::Exit code)
    {
        std::puts(why.c_str());
        return int(code);
    }

    static int ended(const std::string& why)
    {
        return why.empty() ? int(legacy::Cli::Ok) : end(why, legacy::Cli::Failed);
    }
};
