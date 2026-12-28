#include "Errors.h"

#include "updraft/desk/Display.h"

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
#include <mutex>

namespace updraft::desk
{

void Errors::change(::Display* d, bool add)
{
    static const bool once = []
    {
        s_before = XSetErrorHandler(&handle);
        return true;
    }();

    (void)once;

    const std::lock_guard lock(s_lock);

    if (add)
    {
        s_ours.insert(d);
    }
    else
    {
        s_ours.erase(d);
    }
}

int Errors::handle(::Display* d, XErrorEvent* e)
{
    {
        const std::lock_guard lock(s_lock);

        if (s_ours.contains(d))
        {
            ++s_count;
            return 0;
        }
    }

    return s_before ? s_before(d, e) : 0;
}

} // namespace updraft::desk
