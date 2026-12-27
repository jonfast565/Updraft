#include "X11DesktopMonitor.h"

#include "X.h"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>
#include <X11/keysym.h>
#ifdef UPDRAFT_DESK_XDAMAGE
#include <X11/extensions/Xdamage.h>
#endif
#ifdef UPDRAFT_DESK_XRANDR
#include <X11/extensions/Xrandr.h>
#endif
#ifdef UPDRAFT_DESK_XI
#include <X11/extensions/XInput.h>
#include <X11/extensions/XInput2.h>
#endif
#include <sys/ipc.h>
#include <sys/shm.h>
#include <cmath>
#include <cstring>

namespace updraft::desk
{

std::vector<X11DesktopMonitor> X11DesktopMonitor::all(const X& x)
{
    std::vector<X11DesktopMonitor> out;
#ifdef UPDRAFT_DESK_XRANDR
    int n = 0;

    if (XRRMonitorInfo* info = XRRGetMonitors(x.d, x.root(), True, &n))
    {
        for (int i = 0; i < n; ++i)
        {
            char* name = XGetAtomName(x.d, info[i].name);
            out.push_back(
                { name ? name : "Display", info[i].x, info[i].y, info[i].width, info[i].height, info[i].primary != 0 });

            if (name)
            {
                XFree(name);
            }
        }

        XRRFreeMonitors(info);
    }
#endif

    if (out.empty())
    {
        out.push_back(
            { "Screen", 0, 0, DisplayWidth(x.d, DefaultScreen(x.d)), DisplayHeight(x.d, DefaultScreen(x.d)), true });
    }

    return out;
}

} // namespace updraft::desk
