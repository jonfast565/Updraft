#include "MacProcesses.h"
#include "../MacProcess.h"
#include "updraft/manage/ProcessTable.h"

#include <sys/sysctl.h>
#include <unistd.h>

namespace updraft::manage
{

std::vector<Process> MacProcesses::list() const
{
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_ALL, 0 };
    std::size_t size = 0;

    if (sysctl(mib, 3, nullptr, &size, nullptr, 0) != 0)
    {
        return {};
    }

    std::vector<kinfo_proc> all(size / sizeof(kinfo_proc) + 64);

    size = all.size() * sizeof(kinfo_proc);

    if (sysctl(mib, 3, all.data(), &size, nullptr, 0) != 0)
    {
        return {};
    }

    all.resize(size / sizeof(kinfo_proc));

    std::vector<Process> out;

    for (const kinfo_proc& k : all)
    {
        if (k.kp_proc.p_stat == SZOMB)
        {
            continue;
        }

        Process process = MacProcess::from(k);
        process.command = ProcessTable::commandLine(MacProcess::arguments(k.kp_proc.p_pid));
        process.user = userName(k.kp_eproc.e_ucred.cr_uid);

        ProcessTable::protect(&process, std::uint64_t(getpid()));
        out.push_back(std::move(process));
    }

    return out;
}

std::optional<Process> MacProcesses::one(std::uint64_t pid) const
{
    int mib[4] = { CTL_KERN, KERN_PROC, KERN_PROC_PID, int(pid) };
    kinfo_proc k{};

    std::size_t size = sizeof k;
    if (sysctl(mib, 4, &k, &size, nullptr, 0) != 0 || size < sizeof k || k.kp_proc.p_stat == SZOMB)
    {
        return std::nullopt;
    }

    Process process = MacProcess::from(k);

    ProcessTable::protect(&process, std::uint64_t(getpid()));
    return process;
}

} // namespace updraft::manage
