#include "PortalFacts.h"

namespace updraft::desk
{

Permissions PortalFacts::permissions() const
{
    Permissions permissions;

    if (castVersion == 0)
    {
        permissions.view = "unsupported: this desktop's portal does not offer screen sharing";
    }
    else if (!(sources & Monitor))
    {
        permissions.view = "unsupported: this desktop's portal cannot share a whole screen";
    }

    if (!permissions.view.empty())
    {
        permissions.control = permissions.view;
    }
    else if (remoteVersion == 0)
    {
        permissions.control = "unsupported: this desktop's portal offers screen sharing only, not control";
    }
    else if ((devices & (Keyboard | Pointer)) != (Keyboard | Pointer))
    {
        permissions.control = "unsupported: this desktop's portal does not offer both keyboard and mouse";
    }

    permissions.localInput = false; // Wayland tells no program about input it does not get itself
    return permissions;
}

} // namespace updraft::desk
