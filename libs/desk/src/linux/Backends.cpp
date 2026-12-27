#include "updraft/desk/Backends.h"

#include "LinuxBackends.h"
#include "SessionType.h"
#include "updraft/desk/UnsupportedDesktop.h"

namespace updraft::desk
{

#ifndef UPDRAFT_DESK_KMS
std::unique_ptr<Desktop> Backends::unattended()
{
    return std::make_unique<UnsupportedDesktop>("unsupported: this build lacks libdrm");
}

#endif
// A Wayland session without its portal stays unsupported: its X server is not the desktop.
std::unique_ptr<Desktop> Backends::make(const std::string& stateDir)
{
    std::string why = "unsupported: no graphical session";
    std::unique_ptr<Desktop> desktop;

    switch (SessionType::current())
    {
    case SessionType::Kind::Wayland:
        desktop = LinuxBackends::wayland(stateDir, &why);
        break;
    case SessionType::Kind::X11:
        desktop = LinuxBackends::x11(&why);
        break;
    case SessionType::Kind::None:
        break;
    }

    if (desktop)
    {
        return desktop;
    }

    return std::make_unique<UnsupportedDesktop>(why);
}

} // namespace updraft::desk
