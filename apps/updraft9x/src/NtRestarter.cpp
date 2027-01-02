#include "NtRestarter.h"

#include "NtSystem.h"
#include "SystemDll.h"
#include "Win.h"

#include <windows.h>

namespace updraft::win9x
{

bool NtRestarter::may() const
{
    return NtSystem::administrator();
}

bool NtRestarter::allowItself()
{
    const auto open = SystemDll::find<decltype(::OpenProcessToken)>("advapi32.dll", "OpenProcessToken");
    const auto find = SystemDll::find<decltype(::LookupPrivilegeValueA)>("advapi32.dll", "LookupPrivilegeValueA");
    const auto adjust = SystemDll::find<decltype(::AdjustTokenPrivileges)>("advapi32.dll", "AdjustTokenPrivileges");
    HANDLE token = nullptr;

    if (!open || !find || !adjust || !open(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
    {
        return false;
    }

    TOKEN_PRIVILEGES rights = {};
    rights.PrivilegeCount = 1;
    rights.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    const bool given = find(nullptr, "SeShutdownPrivilege", &rights.Privileges[0].Luid) &&
                       adjust(token, FALSE, &rights, 0, nullptr, nullptr) && GetLastError() == ERROR_SUCCESS;

    CloseHandle(token);
    return given;
}

std::string NtRestarter::restart()
{
    const auto shutDown =
        SystemDll::find<decltype(::InitiateSystemShutdownA)>("advapi32.dll", "InitiateSystemShutdownA");

    if (!shutDown || !allowItself())
    {
        return "Windows does not let this account restart the computer";
    }

    return shutDown(nullptr, nullptr, 0, FALSE, TRUE) ? std::string() : Win::error("Windows did not restart");
}

} // namespace updraft::win9x
