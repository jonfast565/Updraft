#include "updraft/agent_run/OpenPrograms.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>

#ifdef __APPLE__
#include <libproc.h>
#elif defined(_WIN32)
#include <windows.h>
#include <psapi.h>
#endif

namespace updraft::agent
{

namespace
{

// Each process with the path of its program, as the system names it: a real path.
using Programs = std::vector<std::pair<std::int64_t, std::string>>;

#ifdef __APPLE__
Programs programs()
{
    std::vector<pid_t> pids(std::size_t(proc_listpids(PROC_ALL_PIDS, 0, nullptr, 0)) / sizeof(pid_t) + 64);

    pids.resize(std::size_t(proc_listpids(PROC_ALL_PIDS, 0, pids.data(), int(pids.size() * sizeof(pid_t)))) /
                sizeof(pid_t));

    Programs out;

    char path[PROC_PIDPATHINFO_MAXSIZE];
    for (const pid_t pid : pids)
    {
        if (const int n = proc_pidpath(pid, path, sizeof path); n > 0)
        {
            out.emplace_back(pid, std::string(path, std::size_t(n)));
        }
    }

    return out;
}
#elif defined(_WIN32)
Programs programs()
{
    std::vector<DWORD> pids(1024);
    DWORD bytes = 0;

    while (EnumProcesses(pids.data(), DWORD(pids.size() * sizeof(DWORD)), &bytes) &&
           bytes == pids.size() * sizeof(DWORD))
    {
        pids.resize(pids.size() * 2);
    }

    pids.resize(bytes / sizeof(DWORD));

    Programs out;

    std::vector<wchar_t> path(32768);
    for (const DWORD pid : pids)
    {
        const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);

        if (!process)
        {
            continue;
        }

        DWORD size = DWORD(path.size());
        if (QueryFullProcessImageNameW(process, 0, path.data(), &size))
        {
            out.emplace_back(pid, base::Fs::utf8(std::filesystem::path(std::wstring(path.data(), size))));
        }

        CloseHandle(process);
    }

    return out;
}
#elif defined(__linux__)
Programs programs()
{
    namespace fs = std::filesystem;

    Programs out;

    std::error_code ec;
    for (fs::directory_iterator it("/proc", ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string pid = it->path().filename().string();

        if (pid.empty() || pid.size() > 10 || pid.find_first_not_of("0123456789") != std::string::npos)
        {
            continue;
        }

        std::error_code hidden; // somebody else's process, for an agent that isn't root
        const fs::path program = fs::read_symlink(it->path() / "exe", hidden);
        if (!hidden)
        {
            out.emplace_back(std::stoll(pid), base::Fs::utf8(program));
        }
    }

    return out;
}
#else
Programs programs()
{
    return {};
}
#endif

} // namespace

std::string OpenPrograms::comparable(std::string path)
{
#ifdef _WIN32
    std::ranges::replace(path, '\\', '/');
    return base::Text::lower(path);
#else
    return path;
#endif
}

std::string OpenPrograms::first(const std::string& folder, std::int64_t but)
{
    const std::vector<std::int64_t> open = in(folder);
    for (const auto& [pid, path] : programs())
    {
        if (pid != but && std::ranges::find(open, pid) != open.end())
        {
            return path;
        }
    }

    return {};
}

std::vector<std::int64_t> OpenPrograms::in(const std::string& folder)
{
    std::error_code ec;
    const std::string real = comparable(base::Fs::utf8(std::filesystem::canonical(base::Fs::path(folder), ec)));
    std::vector<std::int64_t> out;

    if (folder.empty() || ec)
    {
        return out;
    }

    for (const auto& [pid, path] : programs())
    {
        if (const std::string here = comparable(path); here == real || here.starts_with(real + "/"))
        {
            out.push_back(pid);
        }
    }

    return out;
}

} // namespace updraft::agent
