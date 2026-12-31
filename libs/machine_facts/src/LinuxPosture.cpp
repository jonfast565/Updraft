#include "LinuxPosture.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/machine_facts/BlockDevices.h"
#include "updraft/machine_facts/PostureCollector.h"
#include "updraft/machine_facts/PostureParser.h"

#include <algorithm>
#include <filesystem>
#include <system_error>
#ifdef __HAIKU__
#include <OS.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#include <sys/time.h>
#endif

namespace updraft::agent
{

namespace fs = std::filesystem;

PostureFact LinuxPosture::diskEncryption() const
{
    const auto mountinfo = base::Fs::readFile(m_root + "/proc/self/mountinfo", kToolOutput);
    const auto mount = mountinfo ? PostureParser::rootMount(*mountinfo) : std::nullopt;

    if (!mount)
    {
        return PostureFact::unknown("output");
    }

    const BlockDevices devices(m_root);
    std::string name = devices.byNumber(mount->device);

    if (name.empty())
    {
        name = devices.byPath(mount->source); // btrfs has a device number of its own
    }

    if (name.empty())
    {
        return PostureFact::unknown("unsupported"); // overlay, ZFS, NFS
    }

    const auto luks = mount->type == "btrfs" ? devices.all(devices.btrfsMembers(name)) : devices.luks(name);

    return luks == BlockDevices::Luks::Unknown ? PostureFact::unknown("unsupported")
                                               : PostureFact::onOff(luks == BlockDevices::Luks::Yes);
}

PostureFact LinuxPosture::secureBoot() const
{
    const std::string variable = m_root + "/sys/firmware/efi/efivars/SecureBoot-8be4df61-93ca-11d2-aa0d-00e098032b8c";

    if (!base::Fs::existsAny(variable))
    {
        return PostureFact::unknown("unsupported"); // no UEFI, or a container that hides it
    }

    const auto bytes = base::Fs::readFile(variable, 64);

    return bytes ? PostureParser::secureBootVariable(*bytes) : PostureFact::unknown("permission");
}

PostureFact LinuxPosture::firewall() const
{
    if (active("firewalld.service"))
    {
        return PostureFact::onOff(true);
    }

    const auto ufw = base::Fs::readFile(m_root + "/etc/ufw/ufw.conf", 64 * 1024);
    if (ufw && PostureParser::ufwEnabled(*ufw) == true && active("ufw.service"))
    {
        return PostureFact::onOff(true);
    }

    const auto parse = [](const Outcome& o)
    {
        return o.exitCode == 0 ? PostureParser::nftRuleset(o.output) : PostureFact::unknown("failed");
    };

    const PostureFact nft = tool({ "/usr/sbin/nft", "/sbin/nft" }, { "list", "ruleset" }, parse);

    // nft does not show rules of the older iptables, so "off" needs their table to be absent
    const bool off = nft.known() && nft.value.asString() == "off";

    return off && legacyFilter() ? PostureFact::unknown("rules") : nft;
}

PostureFact LinuxPosture::rebootPending() const
{
    if (exists("/run/reboot-required") || exists("/var/run/reboot-required"))
    {
        return PostureFact::yesNo(true);
    }

    if (exists("/usr/bin/needs-restarting"))
    {
        const auto parse = [](const Outcome& o)
        {
            return PostureParser::needsRestarting(o.exitCode, o.output);
        };

        return tool({ "/usr/bin/needs-restarting" }, { "-r" }, parse);
    }

    // the missing file means "no" only where the package that writes it is installed
    return exists("/usr/share/update-notifier/notify-reboot-required") ? PostureFact::yesNo(false)
                                                                       : PostureFact::unknown("unsupported");
}

PostureFact LinuxPosture::updatesPending() const
{
    if (exists("/usr/bin/apt-get"))
    {
        if (!aptLists() || !fresh({ "/var/lib/apt/lists", "/var/lib/apt/periodic/update-success-stamp" }))
        {
            return PostureFact::unknown("stale");
        }

        const auto parse = [](const Outcome& o)
        {
            return o.exitCode == 0 ? PostureParser::aptSimulation(o.output) : PostureFact::unknown("failed");
        };

        return tool({ "/usr/bin/apt-get" }, { "-s", "-o", "Debug::NoLocking=1", "dist-upgrade" }, parse);
    }

    if (!exists("/usr/bin/dnf"))
    {
        return PostureFact::unknown("unsupported");
    }

    if (!freshDnf())
    {
        return PostureFact::unknown("stale");
    }

    const auto countUpdates = [](const Outcome& o)
    {
        return PostureParser::dnfCheckUpdate(o.exitCode, o.output);
    };

    return tool({ "/usr/bin/dnf" }, { "-C", "check-update" }, countUpdates);
}

PostureFact LinuxPosture::tool(const std::vector<std::string>& programs, const std::vector<std::string>& args,
                               const std::function<PostureFact(const Outcome&)>& parse) const
{
    const auto matches = [this](const std::string& p)
    {
        return exists(p);
    };

    const auto it = std::ranges::find_if(programs, matches);

    return it == programs.end() ? PostureFact::unknown("no-tool") : PostureCollector::run(m_exec, *it, args, parse);
}

bool LinuxPosture::active(const std::string& unit) const
{
    const auto parse = [](const Outcome& o)
    {
        return PostureFact::onOff(o.exitCode == 0 && base::Text::trimmed(o.output) == "active");
    };

    const PostureFact fact = tool({ "/usr/bin/systemctl", "/bin/systemctl" }, { "is-active", unit }, parse);

    return fact.known() && fact.value.asString() == "on";
}

bool LinuxPosture::fresh(const std::vector<std::string>& paths) const
{
    const auto matches = [this](const std::string& p)
    {
        std::error_code ec;
        const auto written = fs::last_write_time(base::Fs::path(m_root + p), ec);

        return !ec && fs::file_time_type::clock::now() - written < kFreshLists;
    };

    return std::ranges::any_of(paths, matches);
}

bool LinuxPosture::aptLists() const
{
    std::error_code ec;
    for (fs::directory_iterator it(base::Fs::path(m_root + "/var/lib/apt/lists"), ec), end; !ec && it != end;
         it.increment(ec))
    {
        if (base::Text::contains(base::Fs::utf8(it->path().filename()), "_Packages"))
        {
            return true;
        }
    }

    return false;
}

bool LinuxPosture::freshDnf() const
{
    std::vector<std::string> lists;

    for (const char* cache : { "/var/cache/dnf", "/var/cache/libdnf5" })
    {
        std::error_code ec;
        for (fs::directory_iterator it(base::Fs::path(m_root + cache), ec), end; !ec && it != end; it.increment(ec))
        {
            lists.push_back(std::string(cache) + "/" + base::Fs::utf8(it->path().filename()) + "/repodata/repomd.xml");
        }
    }

    return fresh(lists);
}

} // namespace updraft::agent
