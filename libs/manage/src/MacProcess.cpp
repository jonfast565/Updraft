#include "MacProcess.h"

#include "updraft/base/Process.h"
#include "updraft/manage/Process.h"

#include <algorithm>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <pwd.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/sysctl.h>
#endif

namespace updraft::manage
{

#if !(defined(__linux__)) && (defined(__APPLE__))
Process MacProcess::from(const kinfo_proc& k)
{
    Process process;
    process.pid = std::uint64_t(k.kp_proc.p_pid);
    process.parent = std::uint64_t(k.kp_eproc.e_ppid);
    process.started =
        std::uint64_t(k.kp_proc.p_starttime.tv_sec) * 1000000U + std::uint64_t(k.kp_proc.p_starttime.tv_usec);
    process.name = k.kp_proc.p_comm;

    char path[PROC_PIDPATHINFO_MAXSIZE];
    if (proc_pidpath(k.kp_proc.p_pid, path, sizeof path) > 0)
    {
        const std::string_view whole = path;

        process.name = whole.substr(whole.rfind('/') + 1);
    }

    proc_taskinfo t{};
    if (proc_pidinfo(k.kp_proc.p_pid, PROC_PIDTASKINFO, 0, &t, sizeof t) == int(sizeof t))
    {
        static const mach_timebase_info_data_t base = []
        {
            mach_timebase_info_data_t b;

            mach_timebase_info(&b);
            return b;
        }();

        process.cpuMs = std::uint64_t(double(t.pti_total_user + t.pti_total_system) * base.numer / base.denom / 1e6);
        process.memory = t.pti_resident_size;
    }

    return process;
}

std::string MacProcess::arguments(int pid)
{
    int mib[3] = { CTL_KERN, KERN_PROCARGS2, pid };
    std::string raw(256 * 1024, '\0');
    std::size_t size = raw.size();

    if (sysctl(mib, 3, raw.data(), &size, nullptr, 0) != 0 || size <= sizeof(int))
    {
        return {};
    }

    int count = 0;

    std::copy_n(raw.data(), sizeof count, reinterpret_cast<char*>(&count));
    raw.resize(size);

    std::size_t from = raw.find('\0', sizeof count);

    if (from != std::string::npos)
    {
        from = raw.find_first_not_of('\0', from);
    }

    std::size_t to = from;

    for (int i = 0; i < count && to != std::string::npos; ++i)
    {
        to = raw.find('\0', i ? to + 1 : to);
    }

    return from == std::string::npos || to == std::string::npos ? std::string() : raw.substr(from, to - from);
}

#endif

} // namespace updraft::manage
