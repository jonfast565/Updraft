#include "MacDisk.h"

#include <array>
#include <cstdio>
#include <ctime>
#include <sys/stat.h>
#include <sys/xattr.h>

namespace updraft::files
{

std::unique_ptr<Disk> Disk::here(bool forOthers)
{
    return std::make_unique<MacDisk>(forOthers);
}

std::vector<std::string> MacDisk::fixed() const
{
    return
    {
        "/Applications", "/Library", "/System", "/Users", "/Volumes", "/bin", "/dev", "/private/etc", "/private/tmp",
        "/private/var", "/sbin", "/usr/bin", "/usr/lib", "/usr/libexec", "/usr/local", "/usr/sbin", "/usr/share",
        "/Library/LaunchDaemons", "/Library/Preferences", "/etc", "/var", "/tmp"
    };
}

std::int64_t MacDisk::madeAt(int, const char*, const struct stat& st) const
{
    return std::int64_t(st.st_birthtimespec.tv_sec) * 1000;
}

// What is under /System/Volumes is in "/", too, and the numbers in /.vol are every file once more.
bool MacDisk::searched(const std::string& folder) const
{
    return folder != "/System/Volumes" && folder != "/dev" && folder != "/.vol" && folder != "/.nofollow" &&
           folder != "/.resolve";
}

bool MacDisk::isHidden(const struct stat& st) const
{
    return (st.st_flags & UF_HIDDEN) != 0;
}

int MacDisk::renameNew(int from, const char* name, int to, const char* newName) const
{
    return ::renameatx_np(from, name, to, newName, RENAME_EXCL);
}

// Opened for the first time, the system asks whether it is to be trusted, as for what a browser brought.
void MacDisk::markForeign(const std::string& path)
{
    std::array<char, 64> mark{};
    const int n = std::snprintf(mark.data(), mark.size(), "0081;%llx;Updraft;",
                                static_cast<unsigned long long>(std::time(nullptr)));

    ::setxattr(path.c_str(), "com.apple.quarantine", mark.data(), std::size_t(n), 0, XATTR_NOFOLLOW);
}

} // namespace updraft::files
