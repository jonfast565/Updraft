#include "LinuxCalls.h"
#include "updraft/base/Fs.h"
#include "updraft/base/OsVersion.h"
#include "updraft/base/Text.h"

#include <fstream>
#include <sys/utsname.h>

namespace updraft::base
{

std::string LinuxCalls::firstLine(const char* path)
{
    std::ifstream f(path);
    std::string line;

    if (f)
    {
        std::getline(f, line);
    }

    return Text::trimmed(line);
}

std::string LinuxCalls::machineId() const
{
    const std::string dbus = firstLine("/var/lib/dbus/machine-id");

    return dbus.empty() ? firstLine("/etc/machine-id") : dbus;
}

std::string LinuxCalls::prettyName() const
{
    struct utsname u{};
    const std::string fallback = ::uname(&u) == 0 ? std::string(u.sysname) + " " + u.release : "unknown";

    return OsVersion::linuxPrettyName(OsVersion::readAll, fallback);
}

SystemStats::CpuTimes LinuxCalls::cpuTimes() const
{
    SystemStats::CpuTimes times;

    if (const auto text = Fs::readFile("/proc/stat", 1 << 20))
    {
        times = SystemStats::parseProcStat(*text);
    }

    return times;
}

SystemStats::Space LinuxCalls::memory() const
{
    SystemStats::Space space;

    if (const auto text = Fs::readFile("/proc/meminfo", 1 << 20))
    {
        space = SystemStats::parseMeminfo(*text);
    }

    return space;
}

} // namespace updraft::base
