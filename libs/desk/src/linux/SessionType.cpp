#include "SessionType.h"

#include <cstdlib>

namespace updraft::desk
{

SessionType::Kind SessionType::of(const Env& env)
{
    if (!env("WAYLAND_DISPLAY").empty() || env("XDG_SESSION_TYPE") == "wayland")
    {
        return Kind::Wayland;
    }

    return env("DISPLAY").empty() ? Kind::None : Kind::X11;
}

SessionType::Kind SessionType::current()
{
    return of(
        [](const char* name)
        {
            const char* v = std::getenv(name);
            return std::string(v ? v : "");
        });
}

} // namespace updraft::desk
