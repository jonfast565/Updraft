#include "Restoring.h"

#include "SystemDll.h"

#include <winsvc.h>

namespace updraft::win9x
{

Restoring::Restoring()
{
    const auto open = SystemDll::find<decltype(::OpenProcessToken)>(kAdvapi, "OpenProcessToken");
    const auto look = SystemDll::find<decltype(::LookupPrivilegeValueA)>(kAdvapi, "LookupPrivilegeValueA");

    m_adjust = SystemDll::find<decltype(::AdjustTokenPrivileges)>(kAdvapi, "AdjustTokenPrivileges");

    TOKEN_PRIVILEGES want = {};
    want.PrivilegeCount = 1;
    want.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    if (!open || !look || !m_adjust || !open(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &m_token))
    {
        return;
    }

    DWORD size = sizeof m_before;

    m_on = look(nullptr, "SeRestorePrivilege", &want.Privileges[0].Luid) &&
           m_adjust(m_token, FALSE, &want, sizeof m_before, &m_before, &size);
}

Restoring::~Restoring()
{
    if (m_on)
    {
        m_adjust(m_token, FALSE, &m_before, 0, nullptr, nullptr);
    }

    if (m_token)
    {
        CloseHandle(m_token);
    }
}

} // namespace updraft::win9x
