#include "updraft/machine_facts/BootMark.h"

#include "updraft/base/Fs.h"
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
#include <cstddef>

namespace updraft::agent
{

#ifdef _WIN32
BootMark BootMark::now()
{
    return { {}, std::int64_t(GetTickCount64()) };
}

#endif
#if !(defined(_WIN32)) && (defined(__APPLE__))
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

#endif
#if !(defined(_WIN32)) && !(defined(__APPLE__)) && (defined(__HAIKU__))
// system_time() can go on counting through a restart, and the time of the start in system_info is worked out from it
// and the clock.
BootMark BootMark::now()
{
    team_info kernel{};

    if (get_team_info(B_SYSTEM_TEAM, &kernel) != B_OK)
    {
        return { {}, std::int64_t(system_time() / 1000) };
    }

    return { std::to_string(kernel.start_time), std::int64_t((system_time() - kernel.start_time) / 1000) };
}

#endif
#if !(defined(_WIN32)) && !(defined(__APPLE__)) && !(defined(__HAIKU__))
BootMark BootMark::now()
{
    timespec otherTimespec{};

    clock_gettime(CLOCK_BOOTTIME, &otherTimespec);

    const auto id = base::Fs::readFile("/proc/sys/kernel/random/boot_id", 128);
    return
    {
        id ? base::Text::trimmed(*id) : std::string(),
        std::int64_t(otherTimespec.tv_sec) * 1000 + otherTimespec.tv_nsec / 1000000
    };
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

} // namespace updraft::agent
