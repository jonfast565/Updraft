#include "MacSystem.h"

#include "Rights.h"

#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace updraft::macosx
{

// Root's links on the way were followed when MacOSXComputer::misled() looked. In a folder like /tmp nobody can replace
// what is root's.
bool MacSystem::guarded(const std::string& path) const
{
    constexpr gid_t kWheel = 0;
    constexpr gid_t kAdmin = 80;
    for (std::size_t cut = path.rfind('/'); cut != std::string::npos;
         cut = cut == 0 ? std::string::npos : path.rfind('/', cut - 1))
    {
        struct stat info;

        if (stat(cut == 0 ? "/" : path.substr(0, cut).c_str(), &info) != 0)
        {
            continue;
        }

        const bool ours = (info.st_mode & S_IWOTH) == 0 &&
                          ((info.st_mode & S_IWGRP) == 0 || info.st_gid == kWheel || info.st_gid == kAdmin);
        if (info.st_uid != 0 || (!ours && !(info.st_mode & S_ISVTX)))
        {
            return false;
        }
    }

    return true;
}

std::string MacSystem::rights(const std::string& path) const
{
    struct stat info;

    return lstat(path.c_str(), &info) == 0
               ? Rights{ unsigned(info.st_mode & 07777), int(info.st_uid), int(info.st_gid) }.text()
               : std::string();
}

// The owner first: changing it takes the bits for running as somebody else away.
bool MacSystem::setRights(const std::string& path, const std::string& rights) const
{
    const Rights otherRights = Rights::of(rights);

    return chown(path.c_str(), uid_t(otherRights.owner), gid_t(otherRights.group)) == 0 &&
           chmod(path.c_str(), mode_t(otherRights.mode)) == 0;
}

bool MacSystem::fits(Readers who, const std::string& rights) const
{
    const Rights otherRights = Rights::of(rights);

    if (who == Readers::AsItIs)
    {
        return true;
    }

    return who == Readers::Everyone ? (otherRights.mode & 0444) == 0444
                                    : (otherRights.mode & 077) == 0 && otherRights.owner == 0;
}

std::string MacSystem::rightsFor(Readers who, const std::string& rights) const
{
    Rights otherRights = Rights::of(rights);

    if (who == Readers::Everyone)
    {
        otherRights.mode |= 0444;
    }

    if (who == Readers::Admins)
    {
        otherRights = { 0600, 0, 0 };
    }

    return otherRights.text();
}

bool MacSystem::put(const std::string& from, const std::string& to) const
{
    if (std::rename(from.c_str(), to.c_str()) != 0)
    {
        return false;
    }

    const int folder = ::open(to.substr(0, to.rfind('/') + 1).c_str(), O_RDONLY);

    if (folder < 0)
    {
        return true;
    }

    fsync(folder);
    close(folder);
    return true;
}

} // namespace updraft::macosx
