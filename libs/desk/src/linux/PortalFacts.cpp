#include "PortalFacts.h"

namespace updraft::desk
{

Permissions PortalFacts::permissions() const
{
    Permissions p;

    if (castVersion == 0)
    {
        p.view = "unsupported: this desktop's portal does not offer screen sharing";
    }
    else if (!(sources & Monitor))
    {
        p.view = "unsupported: this desktop's portal cannot share a whole screen";
    }

    if (!p.view.empty())
    {
        p.control = p.view;
    }
    else if (remoteVersion == 0)
    {
        p.control = "unsupported: this desktop's portal offers screen sharing only, not control";
    }
    else if ((devices & (Keyboard | Pointer)) != (Keyboard | Pointer))
    {
        p.control = "unsupported: this desktop's portal does not offer both keyboard and mouse";
    }

    p.localInput = false; // Wayland tells no program about input it does not get itself
    return p;
}

} // namespace updraft::desk
