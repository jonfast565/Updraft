#include "updraft/machine_facts/DiskCollector.h"

#include "LinuxDisks.h"
#include "updraft/base/Fs.h"
#include "updraft/base/SystemStats.h"
#include "updraft/base/Text.h"
#include "updraft/base/Xml.h"
#include "updraft/base/XmlElement.h"

#include <algorithm>
#include <map>
#include <set>
#ifdef __APPLE__
#include <sys/mount.h>
#include <sys/param.h>
#endif
#ifdef __HAIKU__
#include <fs_info.h>
#endif

namespace updraft::agent
{

using base::Fs;
using base::Text;
using base::XmlElement;
using Health = DiskReport::Health;
using Outcome = base::Process::Outcome;

// The value after a key of a property list's dictionary.
const XmlElement* DiskCollector::valueOf(const XmlElement& dict, std::string_view key)
{
    for (std::size_t i = 0; i + 1 < dict.children.size(); ++i)
    {
        if (dict.children[i].name == "key" && dict.children[i].text == key)
        {
            return &dict.children[i + 1];
        }
    }

    return nullptr;
}

std::optional<XmlElement> DiskCollector::rootDict(std::string_view plist)
{
    XmlElement root;

    std::string why;
    if (!base::Xml::read(plist, &root, &why) || root.name != "plist" || root.children.size() != 1 ||
        root.children[0].name != "dict")
    {
        return std::nullopt;
    }

    return root.children[0];
}

std::string DiskCollector::textOf(const XmlElement& dict, std::string_view key)
{
    const XmlElement* element = valueOf(dict, key);

    return element && (element->name == "string" || element->name == "integer") ? element->text : std::string();
}

// "\040" in /proc/self/mountinfo is a space.
std::string DiskCollector::unescaped(std::string_view s)
{
    std::string out;

    const auto octal = [&s](std::size_t i)
    {
        return i < s.size() && s[i] >= '0' && s[i] <= '7';
    };

    for (std::size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] != '\\' || !octal(i + 1) || !octal(i + 2) || !octal(i + 3))
        {
            out += s[i];
            continue;
        }

        out += char((s[i + 1] - '0') * 64 + (s[i + 2] - '0') * 8 + (s[i + 3] - '0'));
        i += 3;
    }

    return out;
}

// What volumes share their space by: a pool of ZFS, a device of btrfs, else the file system itself.
std::string DiskCollector::poolOf(const DiskCollector::Mount& m)
{
    if (m.type == "zfs")
    {
        return "zfs " + m.source.substr(0, m.source.find('/'));
    }

    return m.type == "btrfs" ? m.source : m.device;
}

bool DiskCollector::isVirtual(std::string_view model)
{
    const std::string low = Text::lower(std::string(model));
    for (const char* word : { "virtual", "vmware", "qemu", "vbox", "virtio", "msft", "disk image", "apple disk image" })
    {
        if (Text::contains(low, word))
        {
            return true;
        }
    }

    return false;
}

DiskReport DiskCollector::keepAsleep(DiskReport now, const DiskReport& before)
{
    for (Disk& d : now.disks)
    {
        if (d.reason != "asleep")
        {
            continue;
        }

        const auto matches = [&d](const Disk& o)
        {
            return o.name == d.name && o.model == d.model;
        };

        const auto was = std::ranges::find_if(before.disks, matches);
        if (was != before.disks.end())
        {
            d = *was;
        }
    }

    return now;
}

// 36 35 98:0 /mnt1 /mnt2 rw,noatime master:1 - ext3 /dev/root rw,errors=continue
std::vector<DiskCollector::Mount> DiskCollector::localMounts(std::string_view mountinfo)
{
    static const std::set<std::string, std::less<>> kLocal
    {
        "ext2", "ext3", "ext4", "xfs", "btrfs", "zfs", "f2fs", "jfs", "reiserfs", "bcachefs", "nilfs2", "vfat", "exfat",
        "ntfs", "ntfs3", "fuseblk", "hfsplus"
    };

    std::map<std::string, Mount> byPool;

    for (const std::string& line : Text::split(std::string(mountinfo), '\n'))
    {
        const std::vector<std::string> parts = Text::split(line, ' ');
        const auto dash = std::ranges::find(parts, "-");

        if (parts.size() < 6 || parts.end() - dash < 3)
        {
            continue;
        }

        const Mount otherMount
        {
            parts[2],
            *(dash + 1),
            unescaped(*(dash + 2)),
            unescaped(parts[4])
        };

        // a folder or a file of a volume mounted somewhere else, as containers have them, is not a volume; btrfs mounts
        // its parts that way
        if (!kLocal.contains(otherMount.type) || (parts[3] != "/" && otherMount.type != "btrfs"))
        {
            continue;
        }

        Mount& kept = byPool[poolOf(otherMount)];
        if (kept.at.empty() || otherMount.at.size() < kept.at.size())
        {
            kept = otherMount;
        }
    }

    std::vector<Mount> out;

    for (auto& [pool, m] : byPool)
    {
        out.push_back(std::move(m));
    }

    const auto byAt = [](const Mount& a, const Mount& b)
    {
        return a.at < b.at;
    };

    std::ranges::sort(out,
                      byAt); // "/" first
    return out;
}

DiskReport DiskCollector::fromRoot(const std::string& root, const Exec& exec, const Space& space)
{
    DiskReport out;

    for (const Mount& m : localMounts(Fs::readFile(root + "/proc/self/mountinfo", 1024 * 1024).value_or("")))
    {
        double total = 0;
        double used = 0;
        if (space(m.at, &total, &used))
        {
            out.add(m.at, m.at == "/", total, used);
        }
    }

    out.disks = LinuxDisks(root, exec).all();
    return out;
}

// Its exit code is a set of bits: 1 and 2 mean it could not ask, the others are what it found.
void DiskCollector::smart(int exitCode, std::string_view json, Disk* disk)
{
    const auto said = base::Json::parse(std::string(json));

    if (!said || !said->isObject())
    {
        *disk = LinuxDisks::unknown(*disk, "output");

        return;
    }

    const base::Json& passed = (*said)["smart_status"]["passed"];
    if (passed.isBool())
    {
        disk->health = passed.asBool() ? Health::Good : Health::Failing;
        disk->reason.clear();
        return;
    }

    std::string text;

    for (const base::Json& m : (*said)["smartctl"]["messages"].array())
    {
        text += Text::lower(m["string"].asString()) + "\n";
    }

    const bool asleep =
        Text::contains(text, "standby") || Text::contains(text, "sleep") || !(*said)["power_mode"].isNull();
    const bool refused = Text::contains(text, "permission denied");
    *disk = LinuxDisks::unknown(*disk, asleep         ? "asleep"
                                       : refused      ? "permission"
                                       : exitCode & 2 ? "failed"
                                                      : "unsupported");
}

std::vector<std::string> DiskCollector::macDisks(std::string_view plist)
{
    std::vector<std::string> out;
    const auto dict = rootDict(plist);
    const XmlElement* all = dict ? valueOf(*dict, "WholeDisks") : nullptr;

    if (!all || all->name != "array")
    {
        return out;
    }

    for (const XmlElement& one : all->children)
    {
        if (one.name == "string" && one.text.starts_with("disk") &&
            one.text.find_first_not_of("0123456789", 4) == std::string::npos)
        {
            out.push_back(one.text);
        }
    }

    return out;
}

DiskCollector::Disk DiskCollector::macDisk(const std::string& name, std::string_view plist)
{
    Disk disk
    {
        name,
        {},
        0,
        Health::Unknown,
        {}
    };

    const auto dict = rootDict(plist);

    if (!dict)
    {
        return LinuxDisks::unknown(disk, "output");
    }

    std::int64_t bytes = 0;

    disk.model = textOf(*dict, "MediaName");

    if (Text::toInt64(textOf(*dict, "TotalSize"), &bytes) && bytes > 0)
    {
        disk.sizeGb = double(bytes) / LinuxDisks::kGib;
    }

    const std::string status = textOf(*dict, "SMARTStatus");

    if (textOf(*dict, "VirtualOrPhysical") == "Virtual" || isVirtual(disk.model))
    {
        return LinuxDisks::unknown(disk, "virtual");
    }

    if (status == "Verified")
    {
        disk.health = Health::Good;
    }
    else if (status == "Failing")
    {
        disk.health = Health::Failing;
    }
    else
    {
        disk.reason = "unsupported";
    }

    return disk;
}

std::vector<DiskCollector::Disk> DiskCollector::mac(const Exec& exec)
{
    const std::string tool = "/usr/sbin/diskutil";
    std::vector<Disk> out;
    const Outcome list = exec(tool, { "list", "-plist", "physical" });

    if (!LinuxDisks::silent(list).empty() || list.exitCode != 0)
    {
        return out;
    }

    for (const std::string& name : macDisks(list.output))
    {
        const Outcome outcome = exec(tool, { "info", "-plist", name });
        const std::string why = LinuxDisks::silent(outcome);

        out.push_back(why.empty() ? macDisk(name, outcome.output)
                                  : LinuxDisks::unknown({ name, {}, 0, Health::Unknown, {} }, why));
    }

    return out;
}

#ifdef __APPLE__
// All volumes of an APFS container share its space, so a container is one volume here: "/" when it holds the system.
void DiskCollector::systemVolumes(DiskReport* out)
{
    struct statfs* mounted = nullptr;
    const int n = getmntinfo_r_np(&mounted, MNT_NOWAIT); // what the kernel knows: nobody is asked
    std::set<std::string> seen;

    const auto add = [&](const struct statfs& m, bool system)
    {
        const std::string type = m.f_fstypename;
        const std::string from = m.f_mntfromname;
        const auto slice = from.find('s', from.find("disk") == std::string::npos ? 0 : from.find("disk") + 4);
        if (!seen.insert(type == "apfs" ? from.substr(0, slice) : from).second)
        {
            return;
        }

        out->add(m.f_mntonname, system, double(m.f_blocks) * m.f_bsize / LinuxDisks::kGib,
                 double(m.f_blocks - std::min(m.f_bfree, m.f_blocks)) * m.f_bsize / LinuxDisks::kGib);
    };

    for (int i = 0; i < n; ++i)
    {
        if (std::string(mounted[i].f_mntonname) == "/")
        {
            add(mounted[i], true);
        }
    }

    for (int i = 0; i < n; ++i)
    {
        const std::string type = mounted[i].f_fstypename;
        const bool stores = type == "apfs" || type == "hfs" || type == "msdos" || type == "exfat" || type == "ntfs";

        // the system hides its own helpers, and what can't be written to is a disk image
        if (stores && (mounted[i].f_flags & MNT_LOCAL) && !(mounted[i].f_flags & (MNT_DONTBROWSE | MNT_RDONLY)))
        {
            add(mounted[i], false);
        }
    }

    std::free(mounted);
}

#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
void DiskCollector::systemVolumes(DiskReport* out)
{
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

        out->add(info.volume_name, dev == boot, double(info.total_blocks) * info.block_size / LinuxDisks::kGib,
                 double(info.total_blocks - info.free_blocks) * info.block_size / LinuxDisks::kGib);
    }
}

#endif
#if !(defined(__APPLE__)) && !(defined(__HAIKU__)) && (!defined(_WIN32))
void DiskCollector::systemVolumes(DiskReport*) {}
#endif
#ifndef _WIN32
std::vector<DiskCollector::Disk> DiskCollector::windows()
{
    return {};
} // DiskWindows.cpp has the real one

#endif
DiskReport DiskCollector::collect(const Cancelled& cancelled)
{
    const Exec exec = PostureCollector::processExec(cancelled);

#ifdef __linux__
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

    return fromRoot("", exec, space);
#else
    DiskReport out;

    systemVolumes(&out);
#if defined(__APPLE__)
    out.disks = mac(exec);
#elif defined(_WIN32)
    out.disks = windows();
#endif
    return out;
#endif
}

} // namespace updraft::agent
