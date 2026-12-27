// The Windows part of ProcessTable.
#ifdef _WIN32

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>

#include "updraft/manage/ProcessTable.h"
#include "updraft/base/Text.h"

#include <vector>

namespace updraft::manage
{

namespace
{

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

class WindowsProcess
{
public:
    static std::uint64_t number(const FILETIME& t) { return (std::uint64_t(t.dwHighDateTime) << 32) | t.dwLowDateTime; }

    static bool times(HANDLE h, std::uint64_t* started, std::uint64_t* cpuMs)
    {
        FILETIME made{}, ended{}, kernel{}, user{};

        if (!GetProcessTimes(h, &made, &ended, &kernel, &user))
        {
            return false;
        }

        *started = number(made);
        *cpuMs = (number(kernel) + number(user)) / 10000;
        return true;
    }

    static std::uint64_t memory(HANDLE h)
    {
        PROCESS_MEMORY_COUNTERS m{};
        return GetProcessMemoryInfo(h, &m, sizeof m) ? std::uint64_t(m.WorkingSetSize) : 0;
    }

    static std::string user(HANDLE h)
    {
        HANDLE raw = nullptr;

        if (!OpenProcessToken(h, TOKEN_QUERY, &raw))
        {
            return {};
        }

        const Handle token(raw);
        std::vector<char> room(1024);

        DWORD size = 0;
        if (!GetTokenInformation(token.get(), TokenUser, room.data(), DWORD(room.size()), &size))
        {
            return {};
        }

        wchar_t name[256], domain[256];
        DWORD nameSize = 256, domainSize = 256;
        SID_NAME_USE use{};
        const PSID sid = reinterpret_cast<TOKEN_USER*>(room.data())->User.Sid;
        return LookupAccountSidW(nullptr, sid, name, &nameSize, domain, &domainSize, &use) ? base::Text::fromWide(name)
                                                                                           : std::string();
    }

    // Windows 8.1 and later tell it for a handle; before, the program's name has to do.
    static std::string command(HANDLE h)
    {
        using Query = NTSTATUS(NTAPI*)(HANDLE, ULONG, PVOID, ULONG, PULONG);
        static const auto query = reinterpret_cast<Query>(
            reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess")));
        constexpr ULONG kCommandLine = 60;
        std::vector<char> room(70 * 1024);

        ULONG size = 0;
        if (!query || query(h, kCommandLine, room.data(), ULONG(room.size()), &size) < 0)
        {
            return {};
        }

        const auto* s = reinterpret_cast<const UNICODE_STRING*>(room.data());

        if (!s->Buffer)
        {
            return {};
        }

        return base::Text::fromUtf16(
            std::u16string_view(reinterpret_cast<const char16_t*>(s->Buffer), s->Length / sizeof(wchar_t)));
    }

    // Windows itself stops with one of these.
    static bool critical(HANDLE h)
    {
        BOOL is = FALSE;
        return IsProcessCritical(h, &is) && is;
    }
};

} // namespace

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
        Process p;
        p.pid = e.th32ProcessID;
        p.parent = e.th32ParentProcessID;
        p.name = base::Text::fromWide(e.szExeFile);

        if (const Handle h(p.pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID) : nullptr); h)
        {
            WindowsProcess::times(h.get(), &p.started, &p.cpuMs);
            p.memory = WindowsProcess::memory(h.get());
            p.user = WindowsProcess::user(h.get());
            p.command = WindowsProcess::command(h.get());

            if (WindowsProcess::critical(h.get()))
            {
                p.fixed = "system-process";
            }
        }
        else
        {
            p.fixed = "system-process"; // it can't even be looked at
        }

        if (p.pid <= 4)
        {
            p.fixed = "system-process";
        }

        if (p.pid == GetCurrentProcessId())
        {
            p.fixed = "own-process";
        }

        out.push_back(std::move(p));
    }

    return out;
}

// One handle for the check and the end, so it can't be another process. Windows has no polite way that reaches every program.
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

    const Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE, FALSE, DWORD(pid)));

    if (!h)
    {
        return GetLastError() == ERROR_ACCESS_DENIED ? "permission" : "gone";
    }

    std::uint64_t made = 0, cpu = 0;
    if (!WindowsProcess::times(h.get(), &made, &cpu) || made != started)
    {
        return "gone";
    }

    if (WindowsProcess::critical(h.get()))
    {
        return "system-process";
    }

    if (!TerminateProcess(h.get(), 1))
    {
        return GetLastError() == ERROR_ACCESS_DENIED ? "permission" : "failed";
    }

    return WaitForSingleObject(h.get(), 3000) == WAIT_OBJECT_0 ? "" : "busy";
}

bool ProcessTable::forPerson()
{
    return true;
} // own() goes by the account, also when this runs as an administrator

namespace
{

struct Windows
{
    DWORD pid;
    std::vector<HWND> found;
};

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

}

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

    const Handle h(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, DWORD(p.pid)));

    std::uint64_t made = 0, cpu = 0;
    if (!h || !WindowsProcess::times(h.get(), &made, &cpu) || made != p.started)
    {
        return "gone";
    }

    for (const HWND w : all.found)
    {
        PostMessageW(w, WM_CLOSE, 0, 0);
    }

    return WaitForSingleObject(h.get(), 3000) == WAIT_OBJECT_0 ? "" : "busy";
}

} // namespace updraft::manage

#endif
