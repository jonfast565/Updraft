#include "MacOSXComputer.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Paths.h"
#include "updraft/legacy/Trail.h"

#include <climits>
#include <cstdio>
#include <cstdlib>

#include <CoreServices/CoreServices.h>
#include <dirent.h>
#include <pwd.h>
#include <sys/mount.h>
#include <sys/param.h>
#include <sys/stat.h>
#include <unistd.h>

namespace updraft::macosx
{

using legacy::Computer;

Computer::Kind MacOSXComputer::kind(const std::string& path) const
{
    struct stat s;

    if (lstat(path.c_str(), &s) != 0)
    {
        return Kind::None;
    }

    return S_ISLNK(s.st_mode) ? Kind::Link : S_ISDIR(s.st_mode) ? Kind::Folder : Kind::File;
}

bool MacOSXComputer::removeFolder(const std::string& path)
{
    return rmdir(path.c_str()) == 0;
}

std::optional<std::vector<std::string>> MacOSXComputer::list(const std::string& folder) const
{
    DIR* d = opendir(folder.c_str());

    if (!d)
    {
        return std::nullopt;
    }

    std::vector<std::string> out;

    while (const dirent* e = readdir(d))
    {
        const std::string name = e->d_name;
        if (name != "." && name != "..")
        {
            out.push_back(name);
        }
    }

    closedir(d);
    return out;
}

std::int64_t MacOSXComputer::freeBytes(const std::string& path) const
{
    struct statfs s;

    for (std::string p = path; !p.empty(); p = p.substr(0, p.rfind('/'))) // the folder may not be there yet
    {
        if (statfs(p.c_str(), &s) == 0)
        {
            return std::int64_t(s.f_bavail) * s.f_bsize;
        }
    }

    return statfs("/", &s) == 0 ? std::int64_t(s.f_bavail) * s.f_bsize : -1;
}

std::map<std::string, std::string> MacOSXComputer::places(bool everyone) const
{
    const passwd* me = getpwuid(getuid());
    const std::string home = me && me->pw_dir ? me->pw_dir : "/var/root";
    const std::string support = "/Library/Application Support";
    return
    {
        { "PROGRAMFILES", "/Applications" },
        { "PROGRAMFILES64", "/Applications" },
        { "SMPROGRAMS", "/Applications" },
        { "APPDIR", everyone ? "/Applications" : home + "/Applications" },
        { "PROGRAMDATA", support },
        { "APPDATA", home + support },
        { "LOCALAPPDATA", home + support },
        { "HOME", home },
        { "DESKTOP", home + "/Desktop" },
        { "TEMP", "/tmp" }
    };
}

std::string MacOSXComputer::systemVersion() const
{
    SInt32 major = 0;
    SInt32 minor = 0;
    SInt32 fix = 0;

    if (Gestalt(gestaltSystemVersionMajor, &major) != noErr || Gestalt(gestaltSystemVersionMinor, &minor) != noErr ||
        Gestalt(gestaltSystemVersionBugFix, &fix) != noErr)
    {
        return "0";
    }

    return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(fix);
}

bool MacOSXComputer::administrator() const
{
    return geteuid() == 0;
}

std::optional<std::string> MacOSXComputer::variable(const std::string& name) const
{
    const char* v = getenv(name.c_str());
    return v ? std::optional<std::string>(v) : std::nullopt;
}

void MacOSXComputer::wait(int ms)
{
    for (; ms >= 1000; ms -= 1000)
    {
        sleep(1);
    }

    usleep(useconds_t(ms) * 1000);
}

std::string MacOSXComputer::find(const std::string& program) const
{
    for (const char* in : { "/usr/bin/", "/bin/", "/usr/sbin/", "/sbin/" })
    {
        if (access((in + program).c_str(), X_OK) == 0)
        {
            return in + program;
        }
    }

    return {};
}

int MacOSXComputer::mode(const std::string& path) const
{
    struct stat s;
    return stat(path.c_str(), &s) == 0 ? int(s.st_mode & 07777) : -1;
}

bool MacOSXComputer::setMode(const std::string& path, int mode)
{
    return chmod(path.c_str(), mode_t(mode)) == 0;
}

std::string MacOSXComputer::linkTarget(const std::string& path) const
{
    char target[PATH_MAX];
    const ssize_t n = readlink(path.c_str(), target, sizeof target);
    return n > 0 ? std::string(target, std::size_t(n)) : std::string();
}

bool MacOSXComputer::makeLink(const std::string& target, const std::string& path)
{
    return symlink(target.c_str(), path.c_str()) == 0;
}

bool MacOSXComputer::misled(const std::string& path, bool followed) const
{
    if (geteuid() != 0)
    {
        return false; // it can change nothing that the person could not
    }

    const auto look = [this](const std::string& p) -> std::optional<legacy::Trail::Seen>
    {
        struct stat s;

        if (lstat(p.c_str(), &s) != 0)
        {
            return std::nullopt;
        }

        return legacy::Trail::Seen
        {
            S_ISLNK(s.st_mode) ? linkTarget(p) : std::string(),
            s.st_uid == 0,
            (s.st_mode & (S_IWGRP | S_IWOTH)) != 0,
            (s.st_mode & S_ISVTX) != 0
        };
    };

    return legacy::Trail::misled(path, look, followed ? legacy::Trail::End::Followed : legacy::Trail::End::Itself);
}

std::string MacOSXComputer::shortcutEnding(const std::string& target) const
{
    return legacy::Paths::extension(target) == ".app" ? "" : ".command";
}

std::string MacOSXComputer::makeShortcut(const legacy::Shortcut& s)
{
    const std::string failed = "cannot write " + s.path;

    if (shortcutEnding(s.target).empty())
    {
        return makeLink(s.target, s.path) ? std::string() : failed;
    }

    const auto quoted = [](const std::string& word)
    {
        return " '" + base::Text::replaceAll(word, "'", "'\\''") + "'";
    };

    std::string text = "#!/bin/sh\nexec" + quoted(s.target);

    for (const std::string& word : s.words)
    {
        text += quoted(word);
    }

    text += " \"$@\"\n";
    std::FILE* f = std::fopen(s.path.c_str(), "wb");

    if (!f)
    {
        return failed;
    }

    const bool whole = std::fwrite(text.data(), 1, text.size(), f) == text.size();
    return std::fclose(f) == 0 && whole && setMode(s.path, 0755) ? std::string() : failed;
}

} // namespace updraft::macosx
