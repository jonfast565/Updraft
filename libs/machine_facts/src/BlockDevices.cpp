#include "updraft/machine_facts/BlockDevices.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace updraft::agent
{

namespace fs = std::filesystem;
using base::Fs;

namespace
{

constexpr int kMaxDepth = 12; // far deeper than any real stack
const std::string kBlock = "/sys/block";

} // namespace

std::vector<std::string> BlockDevices::list(const std::string& dir) const
{
    std::vector<std::string> out;

    std::error_code ec;
    for (fs::directory_iterator it(Fs::path(m_root + dir), ec), end; !ec && it != end; it.increment(ec))
    {
        out.push_back(Fs::utf8(it->path().filename()));
    }

    std::ranges::sort(out);
    return out;
}

std::string BlockDevices::line(const std::string& file) const
{
    const auto text = Fs::readFile(m_root + file, 4096);

    return text ? base::Text::trimmed(*text) : std::string();
}

std::string BlockDevices::dirOf(const std::string& name, std::string* disk) const
{
    if (name.empty() || name.find('/') != std::string::npos || name.starts_with("."))
    {
        return {};
    }

    if (Fs::existsAny(m_root + kBlock + "/" + name))
    {
        return kBlock + "/" + name;
    }

    for (const std::string& d : list(kBlock))
    {
        const std::string part = kBlock + "/" + d + "/" + name;

        if (!Fs::existsAny(m_root + part + "/partition"))
        {
            continue;
        }

        if (disk)
        {
            *disk = d;
        }

        return part;
    }

    return {};
}

std::string BlockDevices::byNumber(const std::string& majorMinor) const
{
    for (const std::string& disk : list(kBlock))
    {
        if (line(kBlock + "/" + disk + "/dev") == majorMinor)
        {
            return disk;
        }

        if (std::string part = partByNumber(disk, majorMinor); !part.empty())
        {
            return part;
        }
    }

    return {};
}

std::string BlockDevices::partByNumber(const std::string& disk, const std::string& majorMinor) const
{
    const std::string dir = kBlock + "/" + disk;
    for (const std::string& part : list(dir))
    {
        if (part.starts_with(disk) && line(dir + "/" + part + "/dev") == majorMinor)
        {
            return part;
        }
    }

    return {};
}

std::string BlockDevices::byPath(const std::string& source) const
{
    const std::string mapper = "/dev/mapper/";

    const std::string dev = "/dev/";
    if (!source.starts_with(mapper))
    {
        return source.starts_with(dev) && !dirOf(source.substr(dev.size())).empty() ? source.substr(dev.size())
                                                                                    : std::string();
    }

    for (const std::string& d : list(kBlock))
    {
        if (line(kBlock + "/" + d + "/dm/name") == source.substr(mapper.size()))
        {
            return d;
        }
    }

    return {};
}

std::vector<std::string> BlockDevices::btrfsMembers(const std::string& name) const
{
    for (const std::string& volume : list("/sys/fs/btrfs"))
    {
        const std::vector<std::string> members = list("/sys/fs/btrfs/" + volume + "/devices");
        if (std::ranges::find(members, name) != members.end())
        {
            return members;
        }
    }

    return {};
}

BlockDevices::Luks BlockDevices::all(const std::vector<std::string>& names, int depth) const
{
    Luks result = names.empty() ? Luks::Unknown : Luks::Yes;

    for (const std::string& n : names)
    {
        const Luks one = luks(n, depth);

        if (one == Luks::No)
        {
            return Luks::No;
        }

        if (one == Luks::Unknown)
        {
            result = Luks::Unknown;
        }
    }

    return result;
}

// A mapping that is not LUKS, or an array, is what lies under it. A virtual device (loop, ram, a network disk) says
// nothing about where its data really is.
BlockDevices::Luks BlockDevices::luks(const std::string& name, int depth) const
{
    std::string disk;
    const std::string dir = dirOf(name, &disk);

    if (dir.empty() || depth > kMaxDepth)
    {
        return Luks::Unknown;
    }

    const std::string uuid = line(dir + "/dm/uuid");

    if (uuid.starts_with("CRYPT-LUKS"))
    {
        return Luks::Yes;
    }

    if (uuid.starts_with("CRYPT-") && !uuid.starts_with("CRYPT-VERITY"))
    {
        return Luks::Unknown;
    }

    if (const std::vector<std::string> below = list(dir + "/slaves"); !below.empty())
    {
        return all(below, depth + 1);
    }

    if (!disk.empty())
    {
        return luks(disk, depth + 1);
    }

    static const char* const kDisks[] = { "sd", "nvme", "vd", "hd", "xvd", "mmcblk" };

    const auto matches = [&](const char* p)
    {
        return name.starts_with(p);
    };

    return std::any_of(std::begin(kDisks), std::end(kDisks), matches) ? Luks::No : Luks::Unknown;
}

} // namespace updraft::agent
