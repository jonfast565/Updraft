#include "RiscSystem.h"

#include <cctype>
#include <cstdlib>
#include <ctime>
#include <kernel.h>
#include <swis.h>

namespace updraft::riscos
{

std::string RiscSystem::variable(const std::string& name)
{
    const char* found = std::getenv(name.c_str());

    return found ? found : "";
}

std::string RiscSystem::info(int item)
{
    constexpr int kAbout = 9; // of OS_ReadSysInfo, from RISC OS 5 on
    const char* text = nullptr;

    return _swix(OS_ReadSysInfo, _INR(0, 1) | _OUT(0), kAbout, item, &text) || !text ? std::string() : text;
}

std::string RiscSystem::name()
{
    const std::string number = version();

    return number.empty() ? "RISC OS" : "RISC OS " + number;
}

std::string RiscSystem::version() // "RISC OS 5.30 (04 Apr 2024)" and the like
{
    const std::string text = info(0);
    const std::size_t dot = text.find('.');
    std::size_t from = dot;
    std::size_t to = dot;

    if (dot == std::string::npos)
    {
        return {};
    }

    while (from > 0 && std::isdigit(static_cast<unsigned char>(text[from - 1])))
    {
        --from;
    }

    while (to + 1 < text.size() && std::isdigit(static_cast<unsigned char>(text[to + 1])))
    {
        ++to;
    }

    return text.substr(from, to + 1 - from);
}

std::uint32_t RiscSystem::ticks()
{
    std::uint32_t now = 0;

    _swix(OS_ReadMonotonicTime, _OUT(0), &now);
    return now;
}

std::uint64_t RiscSystem::nanoseconds()
{
    timespec now = {};

    clock_gettime(CLOCK_MONOTONIC, &now);
    return std::uint64_t(now.tv_sec) * 1000000000 + std::uint64_t(now.tv_nsec);
}

std::string RiscSystem::obey(const std::string& command)
{
    const _kernel_oserror* error = _swix(OS_CLI, _IN(0), command.c_str());

    return error ? error->errmess : "";
}

} // namespace updraft::riscos
