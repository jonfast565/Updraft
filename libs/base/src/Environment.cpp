#include "updraft/base/Environment.h"

#include "EnvBlock.h"
#include "updraft/base/Text.h"

#include <cstdlib>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#else
#include <cerrno>
#include <csignal>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h>
#endif
#if !(defined(__APPLE__)) && (defined(__HAIKU__))
#include <FindDirectory.h>
#include <image.h>
#endif
#endif
#include <cstddef>

#ifndef _WIN32
extern char** environ;
#endif
namespace updraft::base
{

bool Environment::Less::operator()(const std::string& a, const std::string& b) const
{
#ifdef _WIN32
    return Text::lower(a) < Text::lower(b);
#else
    return a < b;
#endif
}

Environment Environment::scrubbed(const std::string& os)
{
    // Windows: the machine's own folders and facts. Known folders are stored as "%SystemDrive%\\...", so an installer
    // without SystemDrive cannot find ProgramData.
    static const std::vector<std::string> windowsKeep =
    {
        "SystemRoot", "windir", "SystemDrive", "ProgramData", "ALLUSERSPROFILE", "PUBLIC", "ProgramFiles",
        "ProgramFiles(x86)", "ProgramW6432", "CommonProgramFiles", "CommonProgramFiles(x86)", "CommonProgramW6432",
        "TEMP", "TMP", "ComSpec", "PATHEXT", "OS", "PROCESSOR_ARCHITECTURE", "NUMBER_OF_PROCESSORS", "COMPUTERNAME",
        "USERPROFILE", "APPDATA", "LOCALAPPDATA"
    };

    static const std::vector<std::string> posixKeep = { "HOME", "LANG", "LC_ALL", "TMPDIR", "USER", "LOGNAME" };
    const Environment sys = system();
    Environment env;

    for (const std::string& k : os == "windows" ? windowsKeep : posixKeep)
    {
        if (sys.contains(k))
        {
            env.insert(k, sys.value(k));
        }
    }

    if (os == "windows")
    {
        const std::string root = sys.value("SystemRoot");

        env.insert("PATH", root + "\\System32;" + root + ";" + root + "\\System32\\Wbem;" + root +
                               "\\System32\\WindowsPowerShell\\v1.0");
    }
    else
    {
        env.insert("PATH", "/usr/bin:/bin:/usr/sbin:/sbin");
    }

    return env;
}

Environment Environment::system()
{
    Environment env;
#ifdef _WIN32
    wchar_t* block = GetEnvironmentStringsW();

    for (const wchar_t* p = block; p && *p; p += std::wcslen(p) + 1)
    {
        const std::string wide = Text::fromWide(p);
        const std::size_t eq = wide.find('=', 1); // "=C:=C:\dir" entries start with '='
        if (eq != std::string::npos)
        {
            env.insert(wide.substr(0, eq), wide.substr(eq + 1));
        }
    }

    if (block)
    {
        FreeEnvironmentStringsW(block);
    }
#else
    for (char** p = environ; p && *p; ++p)
    {
        const std::string text(*p);
        const std::size_t eq = text.find('=');
        if (eq != std::string::npos && eq > 0)
        {
            env.insert(text.substr(0, eq), text.substr(eq + 1));
        }
    }
#endif

    return env;
}

bool Environment::contains(const std::string& name) const
{
    return m_vars.count(name) != 0;
}

std::string Environment::value(const std::string& name) const
{
    const auto it = m_vars.find(name);

    return it == m_vars.end() ? std::string() : it->second;
}

void Environment::insert(const std::string& name, const std::string& value)
{
    m_vars[name] = value;
}

void Environment::remove(const std::string& name)
{
    m_vars.erase(name);
}

std::vector<std::string> Environment::entries() const
{
    std::vector<std::string> out;

    for (const auto& [k, v] : m_vars)
    {
        out.push_back(k + "=" + v);
    }

    return out;
}

} // namespace updraft::base
