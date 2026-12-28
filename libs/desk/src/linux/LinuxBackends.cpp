#include "LinuxBackends.h"

#include "SessionType.h"

namespace updraft::desk
{

#ifndef UPDRAFT_DESK_X11
std::unique_ptr<Desktop> LinuxBackends::x11(std::string* why)
{
    *why = "unsupported: this build of Updraft has no X11 support";

    return nullptr;
}

#endif
#ifndef UPDRAFT_DESK_WAYLAND
std::unique_ptr<Desktop> LinuxBackends::wayland(const std::string&, std::string* why)
{
    *why = "unsupported: this build of Updraft has no Wayland support";

    return nullptr;
}

#endif

} // namespace updraft::desk
