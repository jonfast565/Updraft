#include "PosixTrust.h"
#include "updraft/base/Fs.h"

#include <cstdio>
#include <sys/stat.h>
#include <unistd.h>

namespace updraft::base
{

std::string PosixTrust::octal(unsigned mode)
{
    char buf[16];

    std::snprintf(buf, sizeof buf, "%o", mode);
    return buf;
}

bool PosixTrust::isTrusted(const std::string& path, std::string* why) const
{
    struct stat st{};

    if (::lstat(path.c_str(), &st) != 0)
    {
        return fail(why, path + " does not exist");
    }

    if (S_ISLNK(st.st_mode))
    {
        return fail(why, path + " is a symbolic link");
    }

    if (st.st_uid != ::geteuid() && st.st_uid != 0)
    {
        return fail(why, path + " is owned by uid " + std::to_string(st.st_uid) + ", not by this user or root");
    }

    if (st.st_mode & (S_IWGRP | S_IWOTH))
    {
        return fail(why, path + " can be written by other users (mode " + octal(st.st_mode & 07777) + ")");
    }

    return true;
}

bool PosixTrust::isOwnedByUs(const std::string& path) const
{
    struct stat st{};

    return ::lstat(path.c_str(), &st) == 0 && !S_ISLNK(st.st_mode) && (st.st_uid == ::geteuid() || st.st_uid == 0);
}

bool PosixTrust::makePrivateDir(const std::string& dir, int posixMode, std::string* why) const
{
    if (!createDirs(dir))
    {
        return fail(why, "cannot create " + dir);
    }

    struct stat st{};

    if (::lstat(dir.c_str(), &st) != 0 || !S_ISDIR(st.st_mode))
    {
        return fail(why, dir + " is not a directory");
    }

    // only tighten what we own; someone else's directory is refused by the check below
    if (st.st_uid == ::geteuid() && (st.st_mode & 07777) != mode_t(posixMode) &&
        ::chmod(dir.c_str(), mode_t(posixMode)) != 0)
    {
        return fail(why, "cannot restrict " + dir);
    }

    return isTrusted(dir, why);
}

bool PosixTrust::restrictToOwner(const std::string& path, std::string* why) const
{
    struct stat st{};

    if (::lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode))
    {
        return fail(why, path + " does not exist or is a link");
    }

    return ::chmod(path.c_str(), S_ISDIR(st.st_mode) ? 0700 : 0600) == 0 || fail(why, "cannot restrict " + path);
}

bool PosixTrust::shareReadOnly(const std::string& path, std::string* why) const
{
    struct stat st{};

    if (::lstat(path.c_str(), &st) != 0 || S_ISLNK(st.st_mode))
    {
        return fail(why, path + " does not exist or is a link");
    }

    return ::chmod(path.c_str(), S_ISDIR(st.st_mode) ? 0755 : 0644) == 0 ||
           fail(why, "cannot set the permissions of " + path);
}

bool PosixTrust::isPrivate(const std::string& path) const
{
    struct stat st{};

    return ::lstat(path.c_str(), &st) == 0 && (st.st_mode & 077) == 0;
}

bool PosixTrust::onlyAdministratorsChange(const std::string& path) const
{
    std::error_code ec;
    for (std::filesystem::path at = std::filesystem::canonical(native(path), ec); !ec; at = at.parent_path())
    {
        struct stat st{};
        if (::stat(at.c_str(), &st) != 0 || st.st_uid != 0 || (st.st_mode & 0022))
        {
            return false;
        }

        if (at == at.root_path())
        {
            return true;
        }
    }

    return false;
}

} // namespace updraft::base
