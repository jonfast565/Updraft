#include "LinuxDisk.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <array>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/vfs.h>

namespace updraft::files
{

using base::Fs;
using base::Text;

std::unique_ptr<Disk> Disk::here(bool forOthers)
{
    return std::make_unique<LinuxDisk>(forOthers);
}

std::vector<std::string> LinuxDisk::fixed() const
{
    return
    {
        "/bin", "/boot", "/dev", "/etc", "/home", "/lib", "/lib64", "/media", "/mnt", "/opt", "/proc", "/root", "/run",
        "/sbin", "/srv", "/sys", "/tmp", "/usr/bin", "/usr/lib", "/usr/lib64", "/usr/libexec", "/usr/local",
        "/usr/sbin", "/usr/share", "/var/lib", "/var/log", "/var/tmp"
    };
}

bool LinuxDisk::searched(const std::string& folder) const
{
    return folder != "/proc" && folder != "/sys" && folder != "/dev" && folder != "/run";
}

// Not every file system knows, and older ones have no such call in their library.
std::int64_t LinuxDisk::madeAt(int folder, const char* name, const struct stat&) const
{
#ifdef STATX_BTIME
    struct statx st{};
    if (::statx(folder, name, AT_SYMLINK_NOFOLLOW, STATX_BTIME, &st) == 0 && (st.stx_mask & STATX_BTIME))
    {
        return std::int64_t(st.stx_btime.tv_sec) * 1000;
    }
#endif

    return 0;
}

// proc, sysfs, debugfs, tracefs, cgroup, cgroup2, securityfs, efivarfs, bpf and pstore: some of it acts when it is
// read.
bool LinuxDisk::isMadeUp(int fd) const
{
    static constexpr std::array<unsigned long, 10> kKinds
    {
        0x9fa0, 0x62656572, 0x64626720, 0x74726163, 0x27e0eb, 0x63677270, 0x73636673, 0xde5e81e4, 0xcafe4a11, 0x6165676c
    };

    struct statfs fs{};

    return ::fstatfs(fd, &fs) != 0 || std::ranges::find(kKinds, static_cast<unsigned long>(fs.f_type)) != kKinds.end();
}

// Real disks only, and none twice: a container or a snap shows the same one in many places.
std::vector<std::string> LinuxDisk::volumes() const
{
    const std::string mounts = Fs::readFile("/proc/self/mounts", 1024 * 1024).value_or("");
    std::vector<std::string> paths;

    std::vector<std::string> devices;
    for (const std::string& line : Text::split(mounts, '\n'))
    {
        const auto parts = Text::split(line, ' ');
        const bool real =
            parts.size() > 2 && parts[2] != "squashfs" &&
            (parts[0].starts_with("/dev/") || parts[2].starts_with("nfs") || parts[2] == "cifs" || parts[2] == "zfs");
        if (real && parts[1] != "/" && std::ranges::find(devices, parts[0]) == devices.end())
        {
            devices.push_back(parts[0]);
            paths.push_back(Text::replaceAll(parts[1], "\\040", " "));
        }
    }

    return paths;
}

} // namespace updraft::files
