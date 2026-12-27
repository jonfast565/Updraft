// +--------------------------------------------------------------------------------------------------+
// | File:        Open.h                                                                              |
// | Description: Windows NT: one service opened through the service manager, to ask its state,       |
// |              change it or wait for it.                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "WinSystemCalls.h"

#include <winsvc.h>

namespace updraft::win9x
{

class Open
{
public:
    Open(const std::string& name, DWORD rights)
        : m_c(WinSystemCalls::get())
    {
        m_manager = m_c ? m_c->manager(nullptr, nullptr, SC_MANAGER_CONNECT) : nullptr;
        m_service = m_manager ? m_c->open(m_manager, name.c_str(), rights) : nullptr;
        m_error = m_service ? 0 : GetLastError();
    }

    ~Open();

    Open(const Open&) = delete;
    Open& operator=(const Open&) = delete;

    explicit operator bool() const { return m_service != nullptr; }

    operator SC_HANDLE() const { return m_service; }

    const WinSystemCalls* operator->() const { return m_c; }

    DWORD error() const { return m_error; }

    bool status(SERVICE_STATUS* s) const { return m_c->ask(m_service, s) != 0; }

    bool comesTo(DWORD wanted) const;

private:
    const WinSystemCalls* m_c;
    SC_HANDLE m_manager = nullptr;
    SC_HANDLE m_service = nullptr;
    DWORD m_error = 0;
};

} // namespace updraft::win9x
