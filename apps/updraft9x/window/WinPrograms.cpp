#include "WinPrograms.h"

#include "NtSystem.h"
#include "SystemDll.h"
#include "WinServices.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <psapi.h>
#include <tlhelp32.h>

namespace updraft::win9x
{

using legacy::Program;

namespace
{

class Process
{
public:
    explicit Process(DWORD id)
    {
        for (const DWORD rights :
             { DWORD(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ), DWORD(PROCESS_QUERY_INFORMATION), DWORD(0x1000) })
        {
            if (!m_h)
            {
                m_h = OpenProcess(rights, FALSE, id);
            }
        }
    } // the last is Vista's, for programs with more rights

    ~Process()
    {
        if (m_h)
        {
            CloseHandle(m_h);
        }
    }

    Process(const Process&) = delete;
    Process& operator=(const Process&) = delete;

    operator HANDLE() const { return m_h; }

private:
    HANDLE m_h = nullptr;
};

std::int64_t memoryOf(HANDLE process)
{
    static const auto read =
        NtSystem::version() > 0 ? SystemDll::find<decltype(::GetProcessMemoryInfo)>("psapi.dll", "GetProcessMemoryInfo")
                                : nullptr;
    PROCESS_MEMORY_COUNTERS m = {};
    return process && read && read(process, &m, sizeof m) ? std::int64_t(m.WorkingSetSize) : -1;
}

std::string base(const std::string& file)
{
    return file.substr(file.find_last_of('\\') == std::string::npos ? 0 : file.find_last_of('\\') + 1);
}

// "C:\\WINDOWS\\NOTEPAD.EXE" as "Notepad"
std::string called(const std::string& file)
{
    std::string name = base(file);

    if (const std::size_t dot = name.rfind('.'); dot != std::string::npos && dot > 0)
    {
        name.resize(dot);
    }

    if (std::any_of(name.begin(), name.end(),
                    [](char c)
                    {
                        return c >= 'a' && c <= 'z';
                    }))
    {
        return name;
    }

    name = base::Text::lower(name);

    if (!name.empty() && name[0] >= 'a' && name[0] <= 'z')
    {
        name[0] = char(name[0] - 'a' + 'A');
    }

    return name;
}

Program made(std::string id, std::string name, std::string window = {})
{
    Program p;
    p.id = std::move(id);
    p.name = std::move(name);
    p.window = std::move(window);
    return p;
}

} // namespace

std::vector<WinPrograms::Window> WinPrograms::windows()
{
    std::vector<Window> all;
    const auto each = [](HWND w, LPARAM to) -> BOOL CALLBACK
    {
        char title[120] = "",
        kind[64] = "";
        DWORD process = 0;

        if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER) || GetWindowTextA(w, title, sizeof title) == 0)
        {
        return TRUE;
        }

        GetClassNameA(w, kind, sizeof kind);
        GetWindowThreadProcessId(w, &process);
        reinterpret_cast<std::vector<Window>*>(to)->push_back({ w, process, title, kind });
        return TRUE;
    };

    EnumWindows(each, reinterpret_cast<LPARAM>(&all));
    return all;
}

bool WinPrograms::mine(HANDLE process)
{
    if (NtSystem::version() == 0)
    {
        return true; // Windows 3.1 to Me have one user
    }

    static const std::string self = NtSystem::userOf(GetCurrentProcess());
    return process && !self.empty() && NtSystem::userOf(process) == self;
}

bool WinPrograms::sixteenBit(const std::string& file)
{
    std::FILE* f = std::fopen(file.c_str(), "rb");

    if (!f)
    {
        return true; // unknown: it is only asked
    }

    char dos[64] = "", kind[2] = "";
    std::uint32_t at = 0;
    const bool read = std::fread(dos, 1, sizeof dos, f) == sizeof dos;
    std::memcpy(&at, dos + 60, sizeof at);
    const bool pe = read && std::fseek(f, long(at), SEEK_SET) == 0 && std::fread(kind, 1, 2, f) == 2 &&
                    kind[0] == 'P' && kind[1] == 'E';
    std::fclose(f);
    return !pe;
}

// Numbers are used again: with the name, and on NT the moment it started.
std::string WinPrograms::id(DWORD process, const std::string& name, HANDLE handle)
{
    static const auto times = SystemDll::find<decltype(::GetProcessTimes)>("kernel32.dll", "GetProcessTimes");
    FILETIME began = {}, ended = {}, kernel = {}, user = {};

    if (NtSystem::version() == 0 || !handle || !times || !times(handle, &began, &ended, &kernel, &user))
    {
        began = {};
    }

    char number[40];
    std::snprintf(number, sizeof number, "%lx:%lx%08lx:", static_cast<unsigned long>(process),
                  static_cast<unsigned long>(began.dwHighDateTime), static_cast<unsigned long>(began.dwLowDateTime));
    return number + name;
}

DWORD WinPrograms::processOf(const std::string& id)
{
    return DWORD(std::strtoul(id.c_str(), nullptr, 16));
}

bool WinPrograms::fromProcesses(std::vector<Program>* out)
{
    static const auto snapshot =
        SystemDll::find<decltype(::CreateToolhelp32Snapshot)>("kernel32.dll", "CreateToolhelp32Snapshot");
    static const auto first = SystemDll::find<decltype(::Process32First)>("kernel32.dll", "Process32First");
    static const auto next = SystemDll::find<decltype(::Process32Next)>("kernel32.dll", "Process32Next");

    if (NtSystem::win31() || !snapshot || !first || !next)
    {
        return false;
    }

    const HANDLE all = snapshot(TH32CS_SNAPPROCESS, 0);

    if (all == INVALID_HANDLE_VALUE)
    {
        return false;
    }

    std::map<DWORD, std::string> titles;

    for (const Window& w : windows())
    {
        titles.insert({ w.process, w.title });
    }

    PROCESSENTRY32 e = {};
    e.dwSize = sizeof e;

    for (BOOL more = first(all, &e); more; more = next(all, &e))
    {
        const Process process(e.th32ProcessID);

        if (ofWindows(e.szExeFile) || !mine(process))
        {
            continue;
        }

        const auto title = titles.find(e.th32ProcessID);
        const bool asks = title != titles.end();
        Program p = made(id(e.th32ProcessID, base(e.szExeFile), process), called(e.szExeFile),
                         asks ? title->second : "(in the background)");
        p.bytes = memoryOf(process);
        p.asks = asks;
        p.force = NtSystem::version() > 0 || !sixteenBit(e.szExeFile);

        if (!asks && !p.force)
        {
            p.fixed = "It has no window to close, and this Windows cannot force it.";
        }

        out->push_back(std::move(p));
    }

    CloseHandle(all);
    return true;
}

std::vector<Program> WinPrograms::fromWindows()
{
    const auto all = windows();
    const auto theirs = [](const Window& w)
    {
        return w.kind == "Progman" || w.kind == "Shell_TrayWnd" || w.kind == "#32771" || w.kind == UPDRAFT_WINDOW_CLASS;
    }; // the desktop: without it Windows ends

    std::vector<Program> out;

    std::vector<DWORD> seen;
    for (const Window& w : all)
    {
        const bool alone = NtSystem::win31(); // Win32s has no processes for other programs: there each window is one

        const bool skip = std::any_of(all.begin(), all.end(),
                                      [&](const Window& o)
                                      {
                                          return theirs(o) && (alone ? o.handle == w.handle : o.process == w.process);
                                      });
        if (skip || (!alone && std::find(seen.begin(), seen.end(), w.process) != seen.end()))
        {
            continue;
        }

        seen.push_back(w.process);
        char number[24];
        std::snprintf(number, sizeof number, "%lx:", static_cast<unsigned long>(reinterpret_cast<ULONG_PTR>(w.handle)));

        if (alone)
        {
            out.push_back(made(number + w.kind, w.title));
            continue;
        }

        const Process process(w.process);

        if (!mine(process))
        {
            continue;
        }

        Program p = made(id(w.process, "", process), w.title);
        p.bytes = memoryOf(process);
        p.force = true;
        out.push_back(std::move(p));
    }

    return out;
}

std::optional<std::vector<Program>> WinPrograms::list(const std::vector<std::string>& services)
{
    std::vector<Program> out;

    if (!fromProcesses(&out))
    {
        out = fromWindows();
    }

    for (const std::string& name : services)
    {
        out.push_back(WinServices::about(name));
    }

    return out;
}

std::string WinPrograms::end(const Program& program, bool force)
{
    if (program.service)
    {
        return WinServices::restart(program.name);
    }

    const auto now = list({});
    if (std::none_of(now->begin(), now->end(),
                     [&](const Program& p)
                     {
                         return p.id == program.id;
                     }))
    {
        return "It has ended already.";
    }

    const DWORD number = processOf(program.id);

    if (force && !NtSystem::win31())
    {
        const HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, number);
        const bool done = process && TerminateProcess(process, 1);

        if (process)
        {
            CloseHandle(process);
        }

        return done ? "" : "Windows did not allow it.";
    }

    bool asked = false;

    for (const Window& w : windows())
    { // posted, never sent: a program that hangs would hold up this one
        if (NtSystem::win31() ? reinterpret_cast<ULONG_PTR>(w.handle) != number : w.process != number)
        {
            continue;
        }

        asked = PostMessageA(w.handle, WM_CLOSE, 0, 0) || asked;
    }

    return asked ? "" : "It has no window to close.";
}

} // namespace updraft::win9x
