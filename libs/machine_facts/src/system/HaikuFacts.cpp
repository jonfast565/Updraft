#include "HaikuFacts.h"
#include "../LinuxDisks.h"
#include "../LinuxPosture.h"

#include <OS.h>
#include <fs_info.h>
#include <net/if_dl.h>
#include <pwd.h>
#include <unistd.h>

namespace updraft::agent
{

// system_time() can go on counting through a restart, and the time of the start in system_info is worked out from it
// and the clock.
BootMark HaikuFacts::boot() const
{
    team_info kernel{};

    if (get_team_info(B_SYSTEM_TEAM, &kernel) != B_OK)
    {
        return { {}, std::int64_t(system_time() / 1000) };
    }

    return { std::to_string(kernel.start_time), std::int64_t((system_time() - kernel.start_time) / 1000) };
}

Posture HaikuFacts::posture(const PostureCollector::Cancelled& /*cancelled*/) const
{
    // It has no disk encryption, firewall or Secure Boot to ask about; that is said as such, never as "off".
    Posture posture;

    for (const char* fact :
    {
        "security.disk_encryption", "security.firewall", "security.secure_boot", "os.reboot_pending",
        "os.updates_pending"
    })
    {
        posture.facts[fact] = PostureFact::unknown("unsupported");
    }

    posture.bootedAt = LinuxPosture::fromUnix(real_time_clock() - boot().uptimeMs / 1000);
    return posture;
}

DiskReport HaikuFacts::disks(const DiskCollector::Cancelled& /*cancelled*/) const
{
    DiskReport out;

    const dev_t boot = dev_for_path("/boot");
    std::int32_t cookie = 0;
    for (dev_t dev = next_dev(&cookie); dev >= 0; dev = next_dev(&cookie))
    {
        fs_info info{};

        if (fs_stat_dev(dev, &info) != B_OK || !(info.flags & B_FS_IS_PERSISTENT) ||
            (info.flags & (B_FS_IS_READONLY | B_FS_IS_SHARED)))
        {
            continue;
        }

        out.add(info.volume_name, dev == boot, double(info.total_blocks) * info.block_size / LinuxDisks::kGib,
                double(info.total_blocks - info.free_blocks) * info.block_size / LinuxDisks::kGib);
    }

    return out;
}

std::string HaikuFacts::signedIn() const
{
    const passwd* otherPasswd = getpwuid(getuid());

    return otherPasswd ? otherPasswd->pw_name : std::string();
}

std::string HaikuFacts::macOf(const sockaddr* a) const
{
    const auto* link = reinterpret_cast<const sockaddr_dl*>(a);

    return a->sa_family == AF_LINK && link->sdl_alen == 6 ? macText(LLADDR(link)) : std::string();
}

} // namespace updraft::agent
