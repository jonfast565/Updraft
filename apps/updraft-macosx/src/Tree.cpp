#include "Tree.h"

#include "Walk.h"
#include "updraft/legacy/Paths.h"

#include <algorithm>
#include <cstring>
#include <CoreFoundation/CoreFoundation.h>
#include <dirent.h>
#include <fts.h>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>

namespace updraft::macosx
{

using Kind = legacy::Payload::Kind;

bool Tree::exists(const std::string& path)
{
    struct stat info;

    return lstat(path.c_str(), &info) == 0;
}

bool Tree::remove(const std::string& path)
{
    Walk walk(path);
    while (const FTSENT* next = walk.next())
    {
        if (next->fts_info == FTS_DP)
        {
            rmdir(next->fts_accpath);
        }
        else if (next->fts_info != FTS_D)
        {
            unlink(next->fts_accpath);
        }
    }

    return !exists(path);
}

bool Tree::sameDisk(const std::string& a, const std::string& b)
{
    struct stat x, y;

    return stat(a.c_str(), &x) == 0 && stat(b.c_str(), &y) == 0 && x.st_dev == y.st_dev;
}

bool Tree::tidy(const std::string& path)
{
    constexpr gid_t kAdmin = 80;
    Walk walk(path);
    while (const FTSENT* next = walk.next())
    {
        if (next->fts_info == FTS_DP)
        {
            continue;
        }

        if (next->fts_info != FTS_D && next->fts_info != FTS_F && next->fts_info != FTS_SL)
        {
            return false; // a device, or unreadable
        }

        if (geteuid() == 0 && lchown(next->fts_accpath, 0, kAdmin) != 0)
        {
            return false;
        }

        if (next->fts_info != FTS_SL && chmod(next->fts_accpath, (next->fts_statp->st_mode & 0755) | 0600) != 0)
        {
            return false;
        }
    }

    return true;
}

std::vector<std::string> Tree::names(const std::string& folder)
{
    std::vector<std::string> out;
    DIR* otherFolder = opendir(folder.c_str());

    if (!otherFolder)
    {
        return out;
    }

    while (const dirent* otherDirent = readdir(otherFolder))
    {
        if (otherDirent->d_name[0] != '.')
        {
            out.push_back(otherDirent->d_name); // hidden ones neither
        }
    }

    closedir(otherFolder);
    std::sort(out.begin(), out.end());
    return out;
}

Kind Tree::kindOf(const std::string& path, bool lookInside)
{
    struct stat otherInfo;

    if (lstat(path.c_str(), &otherInfo) != 0)
    {
        return Kind::Other;
    }

    const std::string extension = legacy::Paths::extension(path.substr(path.rfind('/') + 1));

    if (S_ISREG(otherInfo.st_mode) && extension != ".pkg")
    {
        char info[32] = {};

        return getxattr(path.c_str(), "com.apple.FinderInfo", info, sizeof info, 0, 0) == ssize_t(sizeof info) &&
                       std::memcmp(info, "APPL", 4) == 0
                   ? Kind::Application
                   : Kind::Other;
    }

    if (!S_ISDIR(otherInfo.st_mode) && !S_ISREG(otherInfo.st_mode))
    {
        return Kind::Other; // the usual link to /Applications
    }

    if (extension == ".pkg" || extension == ".mpkg")
    {
        return Kind::Package;
    }

    if (extension == ".app")
    {
        return exists(path + "/Contents") ? Kind::Application : Kind::Other;
    }

    if (!lookInside)
    {
        return Kind::Other;
    }

    const std::vector<std::string> inside = names(path);

    const auto matches = [&](const std::string& n)
    {
        return kindOf(path + "/" + n, false) == Kind::Application;
    };

    return std::any_of(inside.begin(), inside.end(), matches) ? Kind::Folder : Kind::Other;
}

std::vector<legacy::Payload::Item> Tree::list(const std::string& folder)
{
    std::vector<legacy::Payload::Item> out;

    for (const std::string& n : names(folder))
    {
        out.push_back({ n, kindOf(folder + "/" + n, true) });
    }

    return out;
}

// "" when it has none.
std::string Tree::identity(const std::string& path)
{
    char info[32] = {};
    struct stat otherInfo;
    if (lstat(path.c_str(), &otherInfo) == 0 && S_ISREG(otherInfo.st_mode))
    {
        return getxattr(path.c_str(), "com.apple.FinderInfo", info, sizeof info, 0, 0) == ssize_t(sizeof info)
                   ? std::string(info, 8)
                   : std::string();
    }

    const CFURLRef url = CFURLCreateFromFileSystemRepresentation(nullptr, reinterpret_cast<const UInt8*>(path.data()),
                                                                 CFIndex(path.size()), true);
    const CFBundleRef bundle = url ? CFBundleCreate(nullptr, url) : nullptr;

    if (url)
    {
        CFRelease(url);
    }

    if (!bundle)
    {
        return {};
    }

    char text[512] = {};
    const CFStringRef id = CFBundleGetIdentifier(bundle);
    const bool read = id && CFStringGetCString(id, text, sizeof text, kCFStringEncodingUTF8);

    CFRelease(bundle);
    return read ? std::string(text) : std::string();
}

bool Tree::sameApplication(const std::string& there, const std::string& now)
{
    const Kind kind = kindOf(now, true);

    if (kindOf(there, true) != kind)
    {
        return false;
    }

    if (kind == Kind::Application)
    {
        return !identity(now).empty() && identity(there) == identity(now);
    }

    if (kind != Kind::Folder)
    {
        return false;
    }

    const std::vector<std::string> inside = names(now);

    const auto matches = [&](const std::string& n)
    {
        return kindOf(now + "/" + n, false) == Kind::Application && sameApplication(there + "/" + n, now + "/" + n);
    };

    return std::any_of(inside.begin(), inside.end(), matches);
}

} // namespace updraft::macosx
