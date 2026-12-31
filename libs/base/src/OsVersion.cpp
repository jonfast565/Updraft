#include "updraft/base/OsVersion.h"

#include "system/SystemCalls.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <cstdio>

namespace updraft::base
{

std::string OsVersion::readAll(const std::string& path)
{
    return Fs::readFile(path, std::size_t(1) << 20).value_or(std::string());
}

const char* OsVersion::macCodename(int major, int minor)
{
    static const char* const ten[] =
    {
        "Mavericks", "Yosemite", "El Capitan", "Sierra", "High Sierra", "Mojave", "Catalina", "Big Sur"
    };

    switch (major)
    {
    case 10:
        return minor >= 9 && minor <= 16 ? ten[minor - 9] : nullptr;
    case 11:
        return "Big Sur";
    case 12:
        return "Monterey";
    case 13:
        return "Ventura";
    case 14:
        return "Sonoma";
    case 15:
        return "Sequoia";
    case 26:
        return "Tahoe";
    default:
        return nullptr; // a newer version: just the numbers
    }
}

std::string OsVersion::macPrettyName(int major, int minor, int micro)
{
    std::string version = std::to_string(major) + "." + std::to_string(minor);

    if (micro > 0)
    {
        version += "." + std::to_string(micro);
    }

    const char* name = macCodename(major, minor);

    return name ? "macOS " + std::string(name) + " (" + version + ")" : "macOS " + version;
}

// KEY=value lines; a value in double quotes loses them. Qt's reader drops the last character of a final line that has
// no newline, and so does this one.
bool OsVersion::readEtcFile(const std::string& content, const std::string& idKey, const std::string& versionKey,
                            const std::string& prettyKey, Release& r)
{
    if (content.empty())
    {
        return false;
    }

    const auto unquote = [](std::string s)
    {
        return s.size() >= 2 && s.front() == '"' && s.back() == '"' ? s.substr(1, s.size() - 2) : s;
    };

    std::size_t pos = 0;
    while (pos < content.size())
    {
        std::size_t eol = content.find('\n', pos);

        if (eol == std::string::npos)
        {
            eol = content.size() - 1;
        }

        const std::string line = content.substr(pos, eol - pos);
        if (line.rfind(idKey, 0) == 0)
        {
            r.type = unquote(line.substr(idKey.size()));
        }
        else if (line.rfind(prettyKey, 0) == 0)
        {
            r.pretty = unquote(line.substr(prettyKey.size()));
        }
        else if (line.rfind(versionKey, 0) == 0)
        {
            r.version = unquote(line.substr(versionKey.size()));
        }

        pos = eol + 1;
    }

    return true;
}

std::string OsVersion::linuxPrettyName(const std::function<std::string(const std::string&)>& read,
                                       const std::string& unameFallback)
{
    Release release;

    const auto firstLine = [&](const std::string& path)
    {
        const std::string content = read(path);

        return Text::trimmed(content.substr(0, content.find('\n')));
    };

    const auto osRelease = [&](const std::string& path)
    {
        return readEtcFile(read(path), "ID=", "VERSION_ID=", "PRETTY_NAME=", release);
    };

    if (osRelease("/etc/os-release") || osRelease("/usr/lib/os-release"))
    {
        return release.pretty.empty() ? unameFallback : release.pretty;
    }

    const bool lsb =
        readEtcFile(read("/etc/lsb-release"), "DISTRIB_ID=", "DISTRIB_RELEASE=", "DISTRIB_DESCRIPTION=", release);

    if (lsb && (release.pretty.empty() || release.pretty == release.type))
    {
        // some distributions repeat the id as the description: /etc/<id>-release may say more
        const std::string more = read("/etc/" + Text::lower(release.type) + "-release");
        if (more.size() > Text::utf16Length(release.pretty))
        {
            release.pretty = Text::trimmed(more);
        }
    }

    if (!(lsb && !(release.type.empty() && release.version.empty())))
    {
        if (const std::string rh = firstLine("/etc/redhat-release"); !rh.empty())
        {
            release.pretty = rh;
        }
    }

    return release.pretty.empty() ? unameFallback : release.pretty;
}

std::string OsVersion::prettyName()
{
    return SystemCalls::here().prettyName();
}

std::string OsVersion::kernelVersion()
{
    return SystemCalls::here().kernelVersion();
}

} // namespace updraft::base
