#include "updraft/agent_run/OpenPrograms.h"

#include "system/ProgramList.h"

#include "updraft/base/Fs.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

std::string OpenPrograms::first(const std::string& folder, std::int64_t but)
{
    const std::vector<std::int64_t> open = in(folder);
    for (const auto& [pid, path] : ProgramList::here().programs())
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
    const std::string real =
        ProgramList::here().comparable(base::Fs::utf8(std::filesystem::canonical(base::Fs::path(folder), ec)));
    std::vector<std::int64_t> out;

    if (folder.empty() || ec)
    {
        return out;
    }

    for (const auto& [pid, path] : ProgramList::here().programs())
    {
        if (const std::string here = ProgramList::here().comparable(path); here == real || here.starts_with(real + "/"))
        {
            out.push_back(pid);
        }
    }

    return out;
}

} // namespace updraft::agent
