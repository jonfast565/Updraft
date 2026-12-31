#include "MacPrograms.h"

#include <libproc.h>

namespace updraft::agent
{

ProgramList::Programs MacPrograms::programs() const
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

} // namespace updraft::agent
