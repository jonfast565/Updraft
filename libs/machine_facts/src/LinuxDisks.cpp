#include "LinuxDisks.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/DiskCollector.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#ifdef __APPLE__
#include <sys/mount.h>
#include <sys/param.h>
#endif
#ifdef __HAIKU__
#include <fs_info.h>
#endif

namespace updraft::agent
{

namespace fs = std::filesystem;

std::string LinuxDisks::silent(const Outcome& o)
{
    return !o.started         ? "no-tool"
           : o.cancelled      ? "stopped"
           : o.timedOut       ? "timeout"
           : o.outputTooLarge ? "output"
           : o.crashed        ? "failed"
                              : "";
}

std::vector<DiskReport::Disk> LinuxDisks::all() const
{
    std::vector<DiskReport::Disk> out;
    std::vector<std::string> names;

    std::error_code ec;
    for (fs::directory_iterator it(base::Fs::path(m_root + "/sys/block"), ec), end; !ec && it != end; it.increment(ec))
    {
        names.push_back(base::Fs::utf8(it->path().filename()));
    }

    std::ranges::sort(names);

    for (const std::string& n : names)
    {
        if (real(n))
        {
            out.push_back(judged(n));
        }
    }

    return out;
}

bool LinuxDisks::real(const std::string& name) const
{
    for (const char* no : { "loop", "ram", "zram", "dm-", "md", "sr", "fd", "nbd", "rbd", "drbd", "zd" })
    {
        if (name.starts_with(no))
        {
            return false;
        }
    }

    return sectors(name) > 0;
}

DiskReport::Disk LinuxDisks::judged(const std::string& name) const
{
    const std::string vendor = line(name + "/device/vendor");
    const std::string model = line(name + "/device/model");
    DiskReport::Disk disk
    {
        name,
        model.empty()
            ? std::string()
            : base::Text::trimmed((vendor.starts_with("0x") ? std::string() : vendor + " ") + model),
        sectors(name) * 512 / kGib,
        Health::Unknown,
        {}
    };

    if (name.starts_with("vd") || name.starts_with("xvd") || DiskCollector::isVirtual(disk.model))
    {
        return unknown(disk, "virtual");
    }

    for (const char* tool : { "/usr/sbin/smartctl", "/sbin/smartctl", "/usr/local/sbin/smartctl" })
    {
        if (!base::Fs::existsAny(m_root + tool))
        {
            continue;
        }

        const Outcome outcome = m_exec(tool, { "-j", "-i", "-H", "-n", "standby", "/dev/" + name });

        if (const std::string why = silent(outcome); !why.empty())
        {
            return unknown(disk, why);
        }

        DiskCollector::smart(outcome.exitCode, outcome.output, &disk);
        return disk;
    }

    return unknown(disk, "no-tool");
}

} // namespace updraft::agent
