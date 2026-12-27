// +--------------------------------------------------------------------------------------------------+
// | File:        X.h                                                                                 |
// | Description: A connection of its own for each thread that needs one: Xlib calls block each other |
// |              on a shared one.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Errors.h"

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

// A connection of its own for each thread that needs one: Xlib calls block each other on a shared one.
class X
{
public:
    X()
        : d(XOpenDisplay(nullptr))
    {
        if (d)
        {
            Errors::watch(d);
        }
    }

    ~X();

    X(const X&) = delete;
    X& operator=(const X&) = delete;

    explicit operator bool() const { return d != nullptr; }

    ::Window root() const { return DefaultRootWindow(d); }

    ::Display* d;
};

} // namespace updraft::desk
