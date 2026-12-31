#include "WindowsPrograms.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

ProgramList::Programs WindowsPrograms::programs() const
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

std::string WindowsPrograms::comparable(std::string path) const
{
    std::ranges::replace(path, '\\', '/');
    return base::Text::lower(path);
}

} // namespace updraft::agent
