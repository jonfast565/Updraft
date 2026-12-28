#include "Handle.h"
#include "Windows.h"
#include "WindowsProcess.h"
#ifdef _WIN32
#include "updraft/base/Text.h"
#include "updraft/manage/ProcessTable.h"
#endif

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

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
// The Windows part of ProcessTable.
#endif
#endif
namespace updraft::manage
{

#ifdef _WIN32
std::string ProcessTable::user(std::uint32_t uid)
{
    return std::to_string(uid);
} // of the reader for /proc, which is only tested here

std::vector<Process> ProcessTable::list()
{
    const Handle all(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    PROCESSENTRY32W e{};
    e.dwSize = sizeof e;
    std::vector<Process> out;

    if (!all)
    {
        return out;
    }

    for (BOOL more = Process32FirstW(all.get(), &e); more; more = Process32NextW(all.get(), &e))
    {
        Process process;
        process.pid = e.th32ProcessID;
        process.parent = e.th32ParentProcessID;
        process.name = base::Text::fromWide(e.szExeFile);

        if (const Handle handle(process.pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID)
                                            : nullptr);
            handle)
        {
            WindowsProcess::times(handle.get(), &process.started, &process.cpuMs);
            process.memory = WindowsProcess::memory(handle.get());
            process.user = WindowsProcess::user(handle.get());
            process.command = WindowsProcess::command(handle.get());

            if (WindowsProcess::critical(handle.get()))
            {
                process.fixed = "system-process";
            }
        }
        else
        {
            process.fixed = "system-process"; // it can't even be looked at
        }

        if (process.pid <= 4)
        {
            process.fixed = "system-process";
        }

        if (process.pid == GetCurrentProcessId())
        {
            process.fixed = "own-process";
        }

        out.push_back(std::move(process));
    }

    return out;
}

// One handle for the check and the end, so it can't be another process. Windows has no polite way that reaches every
// program.
std::string ProcessTable::end(std::uint64_t pid, std::uint64_t started, bool)
{
    if (pid <= 4)
    {
        return "system-process";
    }

    if (pid == GetCurrentProcessId())
    {
        return "own-process";
    }

    const Handle handle(
        OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, DWORD(pid)));

    if (!handle)
    {
        return GetLastError() == ERROR_ACCESS_DENIED ? "permission" : "gone";
    }

    std::uint64_t made = 0;
    std::uint64_t cpu = 0;
    if (!WindowsProcess::times(handle.get(), &made, &cpu) || made != started)
    {
        return "gone";
    }

    if (WindowsProcess::critical(handle.get()))
    {
        return "system-process";
    }

    if (!TerminateProcess(handle.get(), 1))
    {
        return GetLastError() == ERROR_ACCESS_DENIED ? "permission" : "failed";
    }

    return WaitForSingleObject(handle.get(), 3000) == WAIT_OBJECT_0 ? "" : "busy";
}

bool ProcessTable::forPerson()
{
    return true;
} // own() goes by the account, also when this runs as an administrator

#endif

namespace
{

#ifdef _WIN32
BOOL CALLBACK collect(HWND w, LPARAM to)
{
    auto* all = reinterpret_cast<Windows*>(to);
    DWORD pid = 0;

    GetWindowThreadProcessId(w, &pid);

    if (pid == all->pid && IsWindowVisible(w) && !GetWindow(w, GW_OWNER))
    {
        all->found.push_back(w);
    }

    return TRUE;
}

#endif

}

#ifdef _WIN32
// Its windows are closed as if by hand, so it can ask what to save. One without a window can only be ended.
std::string ProcessTable::ask(const Process& p)
{
    Windows all
    {
        DWORD(p.pid),
        {}
    };

    EnumWindows(collect, reinterpret_cast<LPARAM>(&all));

    if (all.found.empty())
    {
        return "force";
    }

    const Handle handle(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, DWORD(p.pid)));

    std::uint64_t made = 0;
    std::uint64_t cpu = 0;
    if (!handle || !WindowsProcess::times(handle.get(), &made, &cpu) || made != p.started)
    {
        return "gone";
    }

    for (const HWND w : all.found)
    {
        PostMessageW(w, WM_CLOSE, 0, 0);
    }

    return WaitForSingleObject(handle.get(), 3000) == WAIT_OBJECT_0 ? "" : "busy";
}

#endif

} // namespace updraft::manage
