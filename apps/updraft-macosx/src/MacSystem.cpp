#include "MacSystem.h"

#include <cstdio>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace updraft::macosx
{

namespace
{

struct Rights
{
    unsigned mode = 0644;
    int owner = 0, group = 0;

    static Rights of(const std::string& s)
    {
        Rights r, read;
        return std::sscanf(s.c_str(), "%o %d %d", &read.mode, &read.owner, &read.group) == 3 ? read : r;
    }

    std::string text() const
    {
        char out[64];
        std::snprintf(out, sizeof out, "%o %d %d", mode, owner, group);
        return out;
    }
};

}

// Root's links on the way were followed when MacOSXComputer::misled() looked. In a folder like /tmp nobody can replace what is root's.
bool MacSystem::guarded(const std::string& path) const
{
    constexpr gid_t kWheel = 0, kAdmin = 80;
    for (std::size_t cut = path.rfind('/'); cut != std::string::npos;
         cut = cut == 0 ? std::string::npos : path.rfind('/', cut - 1))
    {
        struct stat s;

        if (stat(cut == 0 ? "/" : path.substr(0, cut).c_str(), &s) != 0)
        {
            continue;
        }

        const bool ours =
            (s.st_mode & S_IWOTH) == 0 && ((s.st_mode & S_IWGRP) == 0 || s.st_gid == kWheel || s.st_gid == kAdmin);
        if (s.st_uid != 0 || (!ours && !(s.st_mode & S_ISVTX)))
        {
            return false;
        }
    }

    return true;
}

std::string MacSystem::rights(const std::string& path) const
{
    struct stat s;
    return lstat(path.c_str(), &s) == 0 ? Rights{ unsigned(s.st_mode & 07777), int(s.st_uid), int(s.st_gid) }.text()
                                        : std::string();
}

// The owner first: changing it takes the bits for running as somebody else away.
bool MacSystem::setRights(const std::string& path, const std::string& rights) const
{
    const Rights r = Rights::of(rights);
    return chown(path.c_str(), uid_t(r.owner), gid_t(r.group)) == 0 && chmod(path.c_str(), mode_t(r.mode)) == 0;
}

bool MacSystem::fits(Readers who, const std::string& rights) const
{
    const Rights r = Rights::of(rights);

    if (who == Readers::AsItIs)
    {
        return true;
    }

    return who == Readers::Everyone ? (r.mode & 0444) == 0444 : (r.mode & 077) == 0 && r.owner == 0;
}

std::string MacSystem::rightsFor(Readers who, const std::string& rights) const
{
    Rights r = Rights::of(rights);

    if (who == Readers::Everyone)
    {
        r.mode |= 0444;
    }

    if (who == Readers::Admins)
    {
        r = { 0600, 0, 0 };
    }

    return r.text();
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
