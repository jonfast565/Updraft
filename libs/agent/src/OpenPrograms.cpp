#include "updraft/agent/OpenPrograms.h"

#include "updraft/base/Fs.h"

#include <filesystem>
#include <vector>

#ifdef __APPLE__
#include <libproc.h>
#endif

namespace updraft::agent {

#ifdef __APPLE__
bool OpenPrograms::under(const std::string &folder)
{
    std::error_code ec;
    const std::string real = base::Fs::utf8(std::filesystem::canonical(base::Fs::path(folder), ec)) + "/";   // the system names real paths
    if (ec) return false;
    std::vector<pid_t> pids(std::size_t(proc_listpids(PROC_ALL_PIDS, 0, nullptr, 0)) / sizeof(pid_t) + 64);
    pids.resize(std::size_t(proc_listpids(PROC_ALL_PIDS, 0, pids.data(), int(pids.size() * sizeof(pid_t)))) / sizeof(pid_t));
    char path[PROC_PIDPATHINFO_MAXSIZE];
    for (const pid_t pid : pids)
        if (const int n = proc_pidpath(pid, path, sizeof path); n > 0 && std::string_view(path, std::size_t(n)).starts_with(real)) return true;
    return false;
}
#else
bool OpenPrograms::under(const std::string &) { return false; }
#endif

} // namespace updraft::agent
