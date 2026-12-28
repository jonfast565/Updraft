#include "updraft/base/OsVersion.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "WinVersion.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/utsname.h>
#endif
#ifdef __APPLE__
#include <sys/sysctl.h>
#endif
#include <cstdio>

namespace updraft::base
{

namespace
{

#ifdef _WIN32
// RtlGetVersion: the real version (GetVersionEx answers what the manifest claims).
WinVersion winVersion()
{
    WinVersion version;
    using Fn = LONG(WINAPI*)(OSVERSIONINFOEXW*);
    const auto fn = reinterpret_cast<Fn>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOEXW info{};
    info.dwOSVersionInfoSize = sizeof info;

    if (fn && fn(&info) == 0)
    {
        version =
        {
            info.dwMajorVersion, info.dwMinorVersion, info.dwBuildNumber, info.wProductType == VER_NT_WORKSTATION
        };
    }

    return version;
}

std::string registryString(const wchar_t* name)
{
    wchar_t buf[256] = {};

    DWORD size = sizeof buf;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, LR"(SOFTWARE\Microsoft\Windows NT\CurrentVersion)", name, RRF_RT_REG_SZ,
                     nullptr, buf, &size) != ERROR_SUCCESS)
    {
        return {};
    }

    return Text::fromWide(buf);
}

const char* winCodename(const WinVersion& v)
{
    if (v.major != 10 || v.minor != 0)
    {
        return nullptr;
    }

    if (v.workstation)
    {
        return v.build >= 22000 ? "11" : "10";
    }

    if (v.build >= 26100)
    {
        return "Server 2025";
    }

    if (v.build >= 20348)
    {
        return "Server 2022";
    }

    if (v.build >= 17763)
    {
        return "Server 2019";
    }

    return "Server 2016";
}

#endif

}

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
#if defined(__APPLE__)
    char buf[64] = {};
    std::size_t len = sizeof buf - 1;
    int major = 0;
    int minor = 0;
    int micro = 0;

    if (sysctlbyname("kern.osproductversion", buf, &len, nullptr, 0) == 0)
    {
        std::sscanf(buf, "%d.%d.%d", &major, &minor, &micro);
    }

    return macPrettyName(major, minor, micro);
#elif defined(_WIN32)
    const WinVersion v = winVersion();
    const char* name = winCodename(v);

    if (!name)
    {
        return "Windows " + std::to_string(v.major) + "." + std::to_string(v.minor);
    }

    std::string out = "Windows " + std::string(name);

    // the "ReleaseId" key stopped changing after Windows 10 20H2 (build 19042)
    const std::string display = registryString(v.build >= 19042 ? L"DisplayVersion" : L"ReleaseId");
    if (!display.empty())
    {
        out += " Version " + display;
    }

    return out;
#elif defined(__HAIKU__)
    struct utsname u{};

    return ::uname(&u) == 0 ? "Haiku " + Text::replaceAll(u.release, "~", "/") : "Haiku"; // R1~beta6 is R1/beta6
#else
    struct utsname u{};
    const std::string fallback = ::uname(&u) == 0 ? std::string(u.sysname) + " " + u.release : "unknown";

    return linuxPrettyName(readAll, fallback);
#endif
}

std::string OsVersion::kernelVersion()
{
#ifdef _WIN32
    const WinVersion v = winVersion();

    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." + std::to_string(v.build);
#else
    struct utsname u{};

    return ::uname(&u) == 0 ? std::string(u.release) : std::string();
#endif
}

} // namespace updraft::base
