#include "Proc.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <pwd.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/sysctl.h>
#endif
#include <cstddef>

namespace updraft::manage
{

std::uint32_t Proc::uid(const std::string& status)
{
    const std::size_t at = status.find("\nUid:");

    if (at == std::string::npos)
    {
        return 0;
    }

    const std::size_t from = status.find_first_of("0123456789", at);
    const std::size_t to = status.find_first_not_of("0123456789", from);

    return from == std::string::npos ? 0 : std::uint32_t(num(std::string_view(status).substr(from, to - from)));
}

} // namespace updraft::manage
