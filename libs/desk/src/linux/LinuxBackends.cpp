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
    std::unique_ptr<Desktop> d;

    switch (SessionType::current())
    {
    case SessionType::Kind::Wayland:
        d = LinuxBackends::wayland(stateDir, &why);
        break;
    case SessionType::Kind::X11:
        d = LinuxBackends::x11(&why);
        break;
    case SessionType::Kind::None:
        break;
    }

    if (d)
    {
        return d;
    }

    return std::make_unique<UnsupportedDesktop>(why);
}

} // namespace updraft::desk
