#include "updraft/agent/Reboot.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#ifdef _WIN32
#include <windows.h>
#endif
#if !(defined(_WIN32)) && (defined(__APPLE__))
#include <sys/sysctl.h>
#include <time.h>
#endif
#if !(defined(_WIN32)) && !(defined(__APPLE__)) && (defined(__HAIKU__))
#include <OS.h>
#endif
#if !(defined(_WIN32)) && !(defined(__APPLE__)) && !(defined(__HAIKU__))
#include <time.h>
#endif

namespace updraft::agent
{

#ifdef _WIN32
// Without /f: Windows lets a program with unsaved work hold the restart up, and the agent then says it did not happen.
std::vector<std::string> Reboot::command()
{
    char dir[MAX_PATH];
    const UINT n = GetSystemDirectoryA(dir, MAX_PATH);

    if (n == 0 || n >= MAX_PATH)
    {
        return {};
    }

    return { std::string(dir, n) + "\\shutdown.exe", "/r", "/t", "0", "/d", "p:0:0" };
}

#endif
#if !(defined(_WIN32)) && (defined(__APPLE__))
std::vector<std::string> Reboot::command()
{
    return { "/sbin/shutdown", "-r", "now" };
}

#endif
#if !(defined(_WIN32)) && !(defined(__APPLE__)) && (defined(__HAIKU__))
std::vector<std::string> Reboot::command()
{
    return { "/bin/shutdown", "-r" };
}

#endif
#if !(defined(_WIN32)) && !(defined(__APPLE__)) && !(defined(__HAIKU__))
std::vector<std::string> Reboot::command()
{
    const bool hasSystemd = base::Fs::existsAny("/run/systemd/system");
    for (const char* program : { "/usr/bin/systemctl", "/bin/systemctl" })
    {
        if (hasSystemd && base::Fs::existsAny(program))
        {
            return { program, "reboot" };
        }
    }

    for (const char* program : { "/usr/sbin/shutdown", "/sbin/shutdown" })
    {
        if (base::Fs::existsAny(program))
        {
            return { program, "-r", "now" };
        }
    }

    return {};
}

#endif
std::string Reboot::run()
{
    const std::vector<std::string> argv = command();

    if (argv.empty())
    {
        return "no tool to restart this machine with";
    }

    base::Process::Options options;
    options.timeoutMs = 20000;
    options.maxOutput = 16 * 1024;
    const auto result = base::Process::run(argv.front(), { argv.begin() + 1, argv.end() }, options);

    if (result.ok())
    {
        return {};
    }

    if (!result.started)
    {
        return argv.front() + " could not start";
    }

    const std::string said = base::Text::trimmed(result.output);

    return argv.front() + (result.timedOut ? " did not answer" : " ended with " + std::to_string(result.exitCode)) +
           (said.empty() ? "" : ": " + said);
}

#ifdef _WIN32
bool Reboot::wanted()
{
    for (const char* key :
         {
             "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Component Based Servicing\\RebootPending",
             "SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\WindowsUpdate\\Auto Update\\RebootRequired"
         })
    {
        HKEY otherKey = nullptr;

        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &otherKey) != ERROR_SUCCESS)
        {
            continue;
        }

        RegCloseKey(otherKey);
        return true;
    }

    return false;
}

#endif
#if !(defined(_WIN32)) && (defined(__linux__))
bool Reboot::wanted()
{
    return base::Fs::existsAny("/run/reboot-required");
} // Debian, Ubuntu and what comes from them

#endif
#if !(defined(_WIN32)) && !(defined(__linux__))
bool Reboot::wanted()
{
    return false;
}

#endif

} // namespace updraft::agent
