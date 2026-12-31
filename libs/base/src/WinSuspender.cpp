#include "WinSuspender.h"

#include <cstdlib>
#include <windows.h>
#include <shellapi.h>
#include <vector>

namespace updraft::base
{

bool WinSuspender::suspendAll(const std::vector<DWORD>& pids)
{
    const NtCall suspend = call("NtSuspendProcess");

    if (!suspend || !call("NtResumeProcess"))
    {
        return false;
    }

    for (const DWORD pid : pids)
    {
        HANDLE handle = OpenProcess(PROCESS_SUSPEND_RESUME, FALSE, pid);

        if (!handle)
        {
            continue; // it has just exited
        }

        if (suspend(handle) >= 0)
        {
            m_held.push_back(handle);
        }
        else
        {
            CloseHandle(handle);
        }
    }

    return true;
}

void WinSuspender::resumeAll()
{
    const NtCall resume = call("NtResumeProcess");
    for (HANDLE h : m_held)
    {
        if (resume)
        {
            resume(h);
        }

        CloseHandle(h);
    }

    m_held.clear();
}

} // namespace updraft::base
