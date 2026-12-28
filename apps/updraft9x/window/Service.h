// +--------------------------------------------------------------------------------------------------+
// | File:        Service.h                                                                           |
// | Description: Windows: one service opened by name, to ask its state, start or stop it and wait    |
// |              for that.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "WinServicesCalls.h"

#include <windows.h>
#include <winsvc.h>
#include <string>

namespace updraft::win9x
{

class Service
{
public:
    Service(const std::string& name, DWORD rights)
        : m_c(WinServicesCalls::get())
    {
        m_manager = m_c ? m_c->manager(nullptr, nullptr, SC_MANAGER_CONNECT) : nullptr;
        m_service = m_manager ? m_c->open(m_manager, name.c_str(), rights) : nullptr;
        m_error = m_service ? 0 : GetLastError();
    }

    ~Service();

    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;

    explicit operator bool() const { return m_service != nullptr; }

    DWORD error() const { return m_error; }

    DWORD state() const
    {
        SERVICE_STATUS s = {};

        return m_c->ask(m_service, &s) ? s.dwCurrentState : 0;
    }

    bool stop();

    bool start() const { return m_c->start(m_service, 0, nullptr); }

    bool comesTo(DWORD wanted) const;

private:
    const WinServicesCalls* m_c;
    SC_HANDLE m_manager = nullptr;
    SC_HANDLE m_service = nullptr;
    DWORD m_error = 0;
};

} // namespace updraft::win9x
