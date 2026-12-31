#include "LinuxFacts.h"
#include "../LinuxDisks.h"
#include "updraft/base/Fs.h"
#include "updraft/base/SystemStats.h"
#include "updraft/base/Text.h"

#include <cstring>
#include <filesystem>
#include <netpacket/packet.h>
#include <time.h>
#include <utmpx.h>

namespace updraft::agent
{

BootMark LinuxFacts::boot() const
{
    timespec otherTimespec{};

    clock_gettime(CLOCK_BOOTTIME, &otherTimespec);

    const auto id = base::Fs::readFile("/proc/sys/kernel/random/boot_id", 128);
    return
    {
        id ? base::Text::trimmed(*id) : std::string(),
        std::int64_t(otherTimespec.tv_sec) * 1000 + otherTimespec.tv_nsec / 1000000
    };
}

GuestProbe::Facts LinuxFacts::guest() const
{
    return GuestProbe::fromRoot("");
}

Posture LinuxFacts::posture(const PostureCollector::Cancelled& cancelled) const
{
    return PostureCollector::fromRoot("", PostureCollector::processExec(cancelled));
}

DiskReport LinuxFacts::disks(const DiskCollector::Cancelled& cancelled) const
{
    const DiskCollector::Exec exec = PostureCollector::processExec(cancelled);

    const auto space = [](const std::string& at, double* total, double* used)
    {
        const auto disk = base::SystemStats::disk(at);

        if (!disk.valid())
        {
            return false;
        }

        *total = double(disk.totalBytes) / LinuxDisks::kGib;
        *used = double(disk.usedBytes) / LinuxDisks::kGib;

        return true;
    };

    return DiskCollector::fromRoot("", exec, space);
}

std::string LinuxFacts::firstLine(const std::string& path)
{
    const auto text = base::Fs::readFile(path, 4096);

    return text ? base::Text::trimmed(text->substr(0, text->find_first_of(std::string("\n\0", 2)))) : std::string();
}

// The firmware's tables; small ARM boards have a device tree instead.
void LinuxFacts::board(ComputerDetails* d) const
{
    const std::string dmi = "/sys/class/dmi/id/";
    const std::string tree = "/proc/device-tree/";

    d->maker = firstLine(dmi + "sys_vendor");
    d->model = firstLine(dmi + "product_name");
    d->serial = ComputerDetails::serialNumber(firstLine(dmi + "product_serial")); // root only

    if (d->model.empty())
    {
        d->model = firstLine(tree + "model");
    }

    if (d->serial.empty())
    {
        d->serial = ComputerDetails::serialNumber(firstLine(tree + "serial-number"));
    }

    for (const std::string& line :
         base::Text::split(base::Fs::readFile("/proc/cpuinfo", 1 << 16).value_or(std::string()), '\n'))
    {
        if (line.starts_with("model name") && line.find(':') != std::string::npos)
        {
            d->processor = base::Text::trimmed(line.substr(line.find(':') + 1));
            break;
        }
    }
}

// Whoever is at the screen, else the first on a terminal.
std::string LinuxFacts::signedIn() const
{
    std::string any;

    setutxent();

    while (const utmpx* otherUtmpx = getutxent())
    {
        if (otherUtmpx->ut_type != USER_PROCESS)
        {
            continue;
        }

        const auto text = [](const auto& field)
        {
            return std::string(field, strnlen(field, sizeof field));
        };

        const std::string user = text(otherUtmpx->ut_user);
        const std::string line = text(otherUtmpx->ut_line);
        const std::string host = text(otherUtmpx->ut_host);

        if (any.empty())
        {
            any = user;
        }

        if (!line.starts_with("tty") && !line.starts_with(":") && !host.starts_with(":"))
        {
            continue;
        }

        endutxent();
        return user;
    }

    endutxent();
    return any;
}

// Linux links a real device.
bool LinuxFacts::isCard(const std::string& name) const
{
    std::error_code ec;

    return std::filesystem::exists("/sys/class/net/" + name + "/device", ec);
}

std::string LinuxFacts::macOf(const sockaddr* a) const
{
    const auto* ll = reinterpret_cast<const sockaddr_ll*>(a);

    return a->sa_family == AF_PACKET && ll->sll_halen == 6 ? macText(ll->sll_addr) : std::string();
}

} // namespace updraft::agent
