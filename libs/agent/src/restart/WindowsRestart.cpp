#include "WindowsRestart.h"

#include <windows.h>

namespace updraft::agent
{

// Without /f: Windows lets a program with unsaved work hold the restart up, and the agent then says it did not happen.
std::vector<std::string> WindowsRestart::command() const
{
    char dir[MAX_PATH];
    const UINT n = GetSystemDirectoryA(dir, MAX_PATH);

    if (n == 0 || n >= MAX_PATH)
    {
        return {};
    }

    return { std::string(dir, n) + "\\shutdown.exe", "/r", "/t", "0", "/d", "p:0:0" };
}

bool WindowsRestart::wanted() const
{
    for (const char* key :
         {
             "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Component Based Servicing\\RebootPending",
             "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WindowsUpdate\\Auto Update\\RebootRequired"
         })
    {
        HKEY otherKey = nullptr;

        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &otherKey) != ERROR_SUCCESS)
        {
            continue;
        }

        RegCloseKey(otherKey);
        return true;
    }

    return false;
}

} // namespace updraft::agent
