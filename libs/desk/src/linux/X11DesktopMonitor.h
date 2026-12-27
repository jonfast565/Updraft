// +--------------------------------------------------------------------------------------------------+
// | File:        X11DesktopMonitor.h                                                                 |
// | Description: Linux: one monitor of an X11 screen, with its place and size.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "X.h"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>
#include <X11/keysym.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <cmath>
#include <cstring>

namespace updraft::desk
{

struct X11DesktopMonitor
{
    std::string name;
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool primary = false;

    static std::vector<X11DesktopMonitor> all(const X& x);

#ifdef UPDRAFT_DESK_XRANDR
private:
    static std::vector<X11DesktopMonitor> fromXrandr(const X& x);
#endif
};

} // namespace updraft::desk
