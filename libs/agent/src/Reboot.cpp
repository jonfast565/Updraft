#include "updraft/agent/Reboot.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <sys/sysctl.h>
#include <time.h>
#elif defined(__HAIKU__)
#include <OS.h>
#else
#include <time.h>
#endif

namespace updraft::agent
{

#ifdef _WIN32
BootMark BootMark::now()
{
    return { {}, std::int64_t(GetTickCount64()) };
}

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
#elif defined(__APPLE__)
BootMark BootMark::now()
{
    char id[64] = {};

    std::size_t size = sizeof id - 1;
    if (sysctlbyname("kern.bootsessionuuid", id, &size, nullptr, 0) != 0)
    {
        id[0] = 0;
    }

    return { id, std::int64_t(clock_gettime_nsec_np(CLOCK_MONOTONIC_RAW) / 1000000) };
}

std::vector<std::string> Reboot::command()
{
    return { "/sbin/shutdown", "-r", "now" };
}
#elif defined(__HAIKU__)
// system_time() can go on counting through a restart, and the time of the start in system_info is worked out from it and the clock.
BootMark BootMark::now()
{
    team_info kernel{};

    if (get_team_info(B_SYSTEM_TEAM, &kernel) != B_OK)
    {
        return { {}, std::int64_t(system_time() / 1000) };
    }

    return { std::to_string(kernel.start_time), std::int64_t((system_time() - kernel.start_time) / 1000) };
}

std::vector<std::string> Reboot::command()
{
    return { "/bin/shutdown", "-r" };
}
#else
BootMark BootMark::now()
{
    timespec t{};
    clock_gettime(CLOCK_BOOTTIME, &t);
    const auto id = base::Fs::readFile("/proc/sys/kernel/random/boot_id", 128);
    return { id ? base::Text::trimmed(*id) : std::string(), std::int64_t(t.tv_sec) * 1000 + t.tv_nsec / 1000000 };
}

std::vector<std::string> Reboot::command()
{
    if (base::Fs::existsAny("/run/systemd/system"))
    {
        for (const char* p : { "/usr/bin/systemctl", "/bin/systemctl" })
        {
            if (base::Fs::existsAny(p))
            {
                return { p, "reboot" };
            }
        }
    }

    for (const char* p : { "/usr/sbin/shutdown", "/sbin/shutdown" })
    {
        if (base::Fs::existsAny(p))
        {
            return { p, "-r", "now" };
        }
    }

    return {};
}
#endif

bool BootMark::another(const BootMark& then, const BootMark& now)
{
    if (!then.id.empty() && !now.id.empty())
    {
        return then.id != now.id;
    }

    return now.uptimeMs < then.uptimeMs;
}

std::string Reboot::run()
{
    const std::vector<std::string> argv = command();

    if (argv.empty())
    {
        return "no tool to restart this machine with";
    }

    base::Process::Options o;
    o.timeoutMs = 20000;
    o.maxOutput = 16 * 1024;
    const auto x = base::Process::run(argv.front(), { argv.begin() + 1, argv.end() }, o);

    if (x.ok())
    {
        return {};
    }

    if (!x.started)
    {
        return argv.front() + " could not start";
    }

    const std::string said = base::Text::trimmed(x.output);
    return argv.front() + (x.timedOut ? " did not answer" : " ended with " + std::to_string(x.exitCode)) +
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
        HKEY k = nullptr;

        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, key, 0, KEY_QUERY_VALUE | KEY_WOW64_64KEY, &k) != ERROR_SUCCESS)
        {
            continue;
        }

        RegCloseKey(k);
        return true;
    }

    return false;
}
#elif defined(__linux__)
bool Reboot::wanted()
{
    return base::Fs::existsAny("/run/reboot-required");
} // Debian, Ubuntu and what comes from them
#else
bool Reboot::wanted()
{
    return false;
}
#endif

} // namespace updraft::agent
